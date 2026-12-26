"""The static memory limit of tools/vita/build.py (#530, docs/vita-main-memory.md) on made-up program headers."""
import importlib.util
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("vita_build", os.path.join(ROOT, "tools", "vita", "build.py"))
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

HEAD = """
Program Headers:
  Type           Offset   VirtAddr   PhysAddr   FileSiz  MemSiz   Flg Align
  LOAD           0x001000 0x81000000 0x81000000 0x%x 0x%x R E 0x1000
  LOAD           0x600000 0x81600000 0x81600000 0x230000 0x%x RW  0x1000
"""


def headers(code, data):
    return HEAD % (code, code, data)


code = 5460160
assert build.static_kib(headers(code, 1024 * 1024)) == (code + 1024 * 1024) // 1024
assert build.static_kib("") == 0
# 0.8.317, which crashed (its sizes by arm-vita-eabi-size), is over the limit; without at_pool's 6 MiB it is under
crashed = 2295704 + 117542004
assert build.static_kib(headers(code, crashed)) > build.STATIC_MAX_KIB
assert build.static_kib(headers(code, crashed - (6 << 20))) <= build.STATIC_MAX_KIB
# no headers read (a tool that failed) must not pass
build.subprocess = type("S", (), {"run": staticmethod(lambda *a, **k: type("P", (), {"stdout": ""})())})
assert not build.static_check("", "none.elf")
print("staticmem_test: PASS")
