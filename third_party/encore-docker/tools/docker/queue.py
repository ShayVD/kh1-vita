#!/usr/bin/env python3
"""Run a command in this machine's Docker queue: one at a time, first come, first served, across every port.

    tools/docker/queue.py CMD [ARG...]        wait for this machine's turn, then exec CMD holding the lock
    tools/docker/run.sh ARGS...               the usual way in: `docker run ARGS` through this queue (README.md)

From spyro-vita tools/docker/run.sh @ 663ceeb (PRs #253, #255), made game-neutral. README.md has the settings, how
a game uses it and how spyro-vita, kh1-vita and atv2-vita switch over.

The lock is a file (ENCORE_DOCKER_LOCK, default ~/.cache/encore/docker.lock) held with flock(2) for as long as CMD
runs: the descriptor survives the exec, so the kernel releases it exactly when CMD (and any child still holding the
descriptor) exits, however it exits. flock alone wakes its waiters in no order, so each waiter leaves a ticket (its
start time and PID) in LOCK.q/ and takes the lock only when its ticket is the oldest live one.

Stale tickets: a ticket whose PID is gone, or whose PID now names a newer process (the ticket records the process's
start time, as `ps -o lstart=` prints it), is removed by the next waiter that looks. A dead holder needs nothing:
its lock went with it.

Older locks (ENCORE_DOCKER_ALSO_LOCK, a ':'-separated list; default spyro-vita's ~/.cache/spyro-vita/docker.lock,
empty for none) are queued for and held too, in the same ticket format, so a game still on its own copy of the old
queue and a game on this one never run beside each other, and keep their first-come order between them.

ENCORE_DQ=0 runs CMD straight away (a quick look inside a container, or one that must run beside another), with
ENCORE_DQ_HELD set to "none" if it was empty, so a script that wraps itself in this queue does not wrap itself again.
Inside a command that already holds the queue (ENCORE_DQ_HELD names its lock) a nested call runs straight away too,
so a script that holds the queue can start several containers without waiting for itself. ENCORE_DQ_LABEL names the job
in the lock file and in what waiters print (default: the command's last arguments). ENCORE_DQ_POLL is the waiters'
poll interval in seconds (default 1).

ENCORE_DQ_WAITLOG names a file to which a waiter appends, as plain lines '<pid> begin <unix time>' and '<pid> end
<unix time>', each stretch of its wait spent behind a job of another session (the holder's session id, getsid(2),
differs from the waiter's, or the holder cannot be read). Waiting behind a job of its own session (a ctest -j whose
tests share the queue) is not logged: that is the caller's own work. port-autopilot's gate sets it, one file per
command, so its --timeout counts only the time the command ran, not the time it queued behind another port's batch.

AP_YIELD (set by port-autopilot's testlock, runlock's 'yield': SLOTS:TICKET:PID:LOCK) names the test slot the
caller holds. A waiter that has waited ENCORE_DQ_YIELD_AFTER seconds (default 60) behind a job that is not one of
the caller's own (the holder is not a descendant of PID) gives that slot up, so the machine's other tests run
meanwhile; at its turn it leaves the queue, takes a slot back in the runlock's order with the runlock's own first
ticket (TICKET.PID in LOCK.q: ahead of everyone who came after it), and queues again with its first ticket, so no
job holds the Docker queue while it waits for a test slot. The wait for the slot is logged to ENCORE_DQ_WAITLOG
like a wait behind another session's job. ENCORE_DQ_YIELD=0 keeps the slot. kh1-vita's make test-linux held the test
lock for 2 h behind another port's container while every gate waited on it (kb test-lock-held-while-queued-for-docker).
"""
import contextlib
import fcntl
import os
import shutil
import signal
import subprocess
import sys
import time

TAG = "encore docker queue"


def lock_paths():
    home = os.path.expanduser("~")
    primary = os.environ.get("ENCORE_DOCKER_LOCK") or os.path.join(home, ".cache", "encore", "docker.lock")
    also = os.environ.get("ENCORE_DOCKER_ALSO_LOCK")
    if also is None:  # unset: the queue this one replaces (spyro-vita PRs #253, #255); set it empty for none
        also = os.path.join(home, ".cache", "spyro-vita", "docker.lock")
    out = []
    for p in [primary] + [a for a in also.split(":") if a]:
        p = os.path.abspath(os.path.expanduser(p))
        if p not in out:
            out.append(p)
    return out


def start_times(pids):
    """{pid: start time} as ps prints it; {} when ps cannot say (then a ticket is checked by its PID alone)."""
    if not pids:
        return {}
    try:
        r = subprocess.run(["ps", "-o", "pid=,lstart=", "-p", ",".join(str(p) for p in sorted(pids))],
                           capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"), timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    if r.returncode != 0 and r.stderr.strip():  # a ps without lstart (busybox); no match at all exits 1 silently
        return None
    out = {}
    for line in r.stdout.splitlines():
        f = line.split(None, 1)
        if len(f) == 2 and f[0].isdigit():
            out[int(f[0])] = " ".join(f[1].split())
    return out


def alive(pid):
    try:
        os.kill(pid, 0)
    except PermissionError:
        return True
    except (ProcessLookupError, OverflowError):
        return False
    return True


def live(q, me, my_stamp):
    """The live tickets in queue directory q, oldest first; stale ones are removed and ours is put back if missing."""
    try:
        names = os.listdir(q)
    except FileNotFoundError:
        os.makedirs(q, exist_ok=True)
        names = []
    if me not in names:  # someone removed it (or the directory): back in our place, which is our start time
        write_ticket(q, me, my_stamp)
        names.append(me)
    tickets = {}
    for n in names:
        try:
            tickets[n] = int(n.split("-")[1])
        except (ValueError, IndexError):
            drop(q, n)
    stamps = start_times({p for n, p in tickets.items() if n != me and alive(p)})
    out = []
    for n, pid in tickets.items():
        ok = n == me or alive(pid)
        if ok and n != me and stamps is not None:
            try:
                with open(os.path.join(q, n)) as f:
                    recorded = " ".join(f.read().split())
            except OSError:
                recorded = ""
            # An empty ticket is an older queue's (spyro-vita's): its PID is all there is to check.
            ok = pid in stamps and (not recorded or recorded == stamps[pid])
        if ok:
            out.append(n)
        else:
            drop(q, n)
    return sorted(out)


def drop(q, n):
    try:
        os.remove(os.path.join(q, n))
    except OSError:
        pass


def write_ticket(q, name, stamp):
    os.makedirs(q, exist_ok=True)
    with open(os.path.join(q, name), "w") as f:
        f.write(stamp + "\n" if stamp else "")


def holder(fd, path):
    try:
        held = os.pread(fd, 400, 0).decode("utf-8", "replace").strip()
    except OSError:
        held = ""
    if not held:
        return "nothing yet"
    try:
        pid = int(held.split()[1])
    except (ValueError, IndexError):
        pid = 0
    if pid and not alive(pid):
        return "nothing (last: %s)" % held
    return held if path is None else "%s [%s]" % (held, path)


def holder_pid(fd):
    try:
        return int(os.pread(fd, 400, 0).decode("utf-8", "replace").split()[1])
    except (OSError, ValueError, IndexError):
        return 0


def foreign(pid):
    """is the job holding the queue another session's (or unknown)? Ours shares our session id"""
    if not pid or not alive(pid):
        return True
    try:
        return os.getsid(pid) != os.getsid(0)
    except OSError:
        return True


class WaitLog:
    """ENCORE_DQ_WAITLOG: the stretches of this waiter's wait spent behind another session's job (begin/end lines)"""

    def __init__(self, path):
        self.path, self.open = path, False

    def mark(self, waiting):
        if not self.path or waiting == self.open:
            return
        self.open = waiting
        try:
            fd = os.open(self.path, os.O_WRONLY | os.O_APPEND | os.O_CREAT, 0o644)
            try:
                os.write(fd, ("%d %s %.3f\n" % (os.getpid(), "begin" if waiting else "end", time.time())).encode())
            finally:
                os.close(fd)
        except OSError:  # a log that cannot be written only loses the caller its accounting
            pass


def parent_of(pid):
    try:
        r = subprocess.run(["ps", "-o", "ppid=", "-p", str(pid)], capture_output=True, text=True, timeout=10)
        return int(r.stdout.split()[0])
    except (OSError, subprocess.SubprocessError, ValueError, IndexError):
        return 0


def descends(pid, ancestor):
    """is pid ancestor or one of its descendants?"""
    for _ in range(64):
        if pid == ancestor:
            return True
        if pid <= 1:
            return False
        pid = parent_of(pid)
    return False


class TestSlot:
    """AP_YIELD: the port-autopilot test slot (env.sh.tmpl's runlock) the caller holds, given up while this waits
    behind another job and taken back at its turn. Speaks runlock's protocol: slot directories LOCK, LOCK.1, ...
    holding the holder's PID in pid; tickets LOCK.q/<%020d ns>.<pid>, the oldest live one taking a free slot."""

    def __init__(self, spec, after, poll):
        n, self.ticket, pid, self.lock = spec.split(":", 3)
        self.n, self.pid = int(n), int(pid)
        if self.n < 1 or not self.ticket.isdigit() or not self.lock:
            raise ValueError(spec)
        self.after, self.poll = after, poll
        self.since, self.given, self.t0 = None, False, None
        self.mine_ticket = os.path.join(self.lock + ".q", "%s.%d" % (self.ticket, self.pid))

    @classmethod
    def from_env(cls, poll):
        spec = os.environ.get("AP_YIELD")
        if not spec or os.environ.get("ENCORE_DQ_YIELD", "1") == "0":
            return None
        try:
            return cls(spec, float(os.environ.get("ENCORE_DQ_YIELD_AFTER", "60")), poll)
        except ValueError:
            sys.stderr.write("%s: AP_YIELD=%r is not SLOTS:TICKET:PID:LOCK; keeping the test slot\n" % (TAG, spec))
            return None

    def slots(self):
        return [self.lock] + ["%s.%d" % (self.lock, k) for k in range(1, self.n)]

    def held(self):
        """the slot directory the caller holds, or None"""
        for d in self.slots():
            try:
                with open(os.path.join(d, "pid")) as f:
                    if f.read().strip() == str(self.pid):
                        return d
            except OSError:
                pass
        return None

    @contextlib.contextmanager
    def guard(self):
        """one waiter of the caller's at a time (a ctest -j's containers share the caller's slot)"""
        fd = os.open(self.lock + ".yield", os.O_RDWR | os.O_CREAT, 0o644)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            yield
        finally:
            os.close(fd)

    def waiting(self, holder):
        """called while this waits in the queue; gives the slot up once it has waited long enough behind a job
        that is not the caller's own"""
        if self.given or not alive(self.pid):
            return
        if holder and alive(holder) and descends(holder, self.pid):
            self.since = None
            return
        now = time.time()
        if self.since is None:
            self.since = now
        if now - self.since < self.after:
            return
        with self.guard():
            d = self.held()
            if d:
                shutil.rmtree(d, ignore_errors=True)
                sys.stderr.write("%s: gave the test slot up (%s) after %.0f s behind another job\n"
                                 % (TAG, os.path.basename(d), now - self.since))
        self.given, self.t0 = True, now

    def take_back(self):
        """at this waiter's turn: wait for a slot in runlock's order, with the runlock's first ticket"""
        while True:
            if not alive(self.pid):  # the caller is gone: nothing to hold the slot for
                self.drop()
                self.given = False
                return
            with self.guard():
                d = self.held()
                if not d:
                    d = self.try_take()
                if d:
                    self.drop()
                    sys.stderr.write("%s: took a test slot back (%s) after %.0f s without it\n"
                                     % (TAG, os.path.basename(d), time.time() - self.t0))
                    self.given, self.since = False, None
                    return
            time.sleep(self.poll)

    def try_take(self):
        q = self.lock + ".q"
        os.makedirs(q, exist_ok=True)
        if not os.path.exists(self.mine_ticket):
            open(self.mine_ticket, "a").close()
        for n in os.listdir(q):
            try:
                ok = alive(int(n.rsplit(".", 1)[1]))
            except (ValueError, IndexError):
                ok = True  # not runlock's: leave it
            if not ok:
                drop(q, n)
        first = sorted(os.listdir(q))
        if not first or os.path.join(q, first[0]) != self.mine_ticket:
            return None
        for d in self.slots():
            try:
                os.mkdir(d)
            except FileExistsError:
                try:
                    with open(os.path.join(d, "pid")) as f:
                        p = int(f.read().strip())
                    if not alive(p):
                        shutil.rmtree(d, ignore_errors=True)  # a dead holder: free from the next look
                except (OSError, ValueError):
                    with contextlib.suppress(OSError):
                        if time.time() - os.stat(d).st_mtime > 60:  # no pid, over a minute old (as runlock)
                            shutil.rmtree(d, ignore_errors=True)
                continue
            except OSError:
                continue
            with open(os.path.join(d, "pid"), "w") as f:
                f.write("%d\n" % self.pid)
            return d
        return None

    def drop(self):
        with contextlib.suppress(OSError):
            os.remove(self.mine_ticket)


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        sys.stdout.write(__doc__)
        return 0 if argv else 2
    paths = lock_paths()
    nested = os.environ.get("ENCORE_DQ_HELD")
    if os.environ.get("ENCORE_DQ", "1") == "0" or (nested and os.path.abspath(nested) == paths[0]):
        # A script that wraps itself (README "Using it from a game") re-runs only while ENCORE_DQ_HELD is empty, so
        # skipping the queue sets it too, else the script would exec itself through here for ever. "none" names no
        # lock: a child that sets ENCORE_DQ=1 again still queues, in this copy and in every older one.
        if not nested:
            os.environ["ENCORE_DQ_HELD"] = "none"
        os.execvp(argv[0], argv)
    poll = float(os.environ.get("ENCORE_DQ_POLL", "1"))
    label = os.environ.get("ENCORE_DQ_LABEL") or " ".join(argv[-6:])[:200]

    fds = []
    for p in paths:
        os.makedirs(os.path.dirname(p), exist_ok=True)
        fds.append(os.open(p, os.O_RDWR | os.O_CREAT, 0o644))
    queues = [p + ".q" for p in paths]
    me = "%020d-%d" % (time.time_ns(), os.getpid())
    my_stamp = (start_times({os.getpid()}) or {}).get(os.getpid(), "")
    for q in queues:
        write_ticket(q, me, my_stamp)
    held = [False] * len(paths)
    said = None
    waitlog = WaitLog(os.environ.get("ENCORE_DQ_WAITLOG"))
    slot = TestSlot.from_env(poll)
    for sig in (signal.SIGTERM, signal.SIGHUP):  # leave no ticket behind (exec resets these to the default)
        signal.signal(sig, lambda n, _f: sys.exit(128 + n))
    try:
        while True:
            lines = [live(q, me, my_stamp) for q in queues]
            blocked = None
            if slot and slot.given and all(t[0] == me for t in lines):
                # our turn, but the test slot went while we waited: leave the queue (so no one waits on us while
                # we wait for a slot), take a slot back, then queue again with our first ticket
                for q in queues:
                    drop(q, me)
                waitlog.mark(True)
                slot.take_back()
                continue
            if all(t[0] == me for t in lines):
                for i, fd in enumerate(fds):
                    if not held[i]:
                        try:
                            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                            held[i] = True
                        except BlockingIOError:
                            blocked = i
                            break
                if all(held):
                    break
            i = 0 if blocked is None else blocked
            hp = holder_pid(fds[i])
            waitlog.mark(foreign(hp))
            if slot:
                slot.waiting(hp)
            ahead = max(t.index(me) for t in lines)
            state = (ahead, blocked)
            if said != state:
                sys.stderr.write("%s: %d waiting ahead; running: %s\n"
                                 % (TAG, ahead, holder(fds[i], None if i == 0 else paths[i])))
                said = state
            time.sleep(poll)
    except BaseException:
        waitlog.mark(False)
        for q in queues:
            drop(q, me)
        if slot:
            slot.drop()
        raise
    waitlog.mark(False)
    if said is not None:
        sys.stderr.write("%s: running\n" % TAG)
    for q in queues:
        drop(q, me)
    info = "pid %d since %s in %s: %s\n" % (os.getpid(), time.strftime("%H:%M:%S"), os.getcwd(), label)
    for fd in fds:
        os.ftruncate(fd, 0)
        os.pwrite(fd, info.encode(), 0)
        os.set_inheritable(fd, True)
    os.environ["ENCORE_DQ_HELD"] = paths[0]
    os.execvp(argv[0], argv)


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except KeyboardInterrupt:
        sys.exit(130)
