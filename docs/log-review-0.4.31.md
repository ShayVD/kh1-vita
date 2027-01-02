# Vita log review for 0.4.31

The January 1, 2027 FTP snapshot of `ux0:data/kh1/kh1.log` is stored locally at
`build/hw/20270101-1449/kh1.log` (40,787,364 bytes, SHA-256
`36252dff87f888fd26c0a6874578526b040000386e465c6f473974d2d3319add`).
It covers 602 watchdog samples and ends at frame 70920 without a recorded crash or clean shutdown.
No bad DMA sends or texture allocation failures were reported.

- [#588](https://github.com/ShayVD/kh1-vita/issues/588) tracks the Olympus Coliseum slowdown.
  Between frames 52770 and 52906 only 69 pictures appeared in 4.018 seconds.
  Compare the longer stretches with
  `python3 tools/vita/runstat.py 52560-53500,46000-47500 build/hw/20270101-1449`.
- [#589](https://github.com/ShayVD/kh1-vita/issues/589) tracks three short audio buffers in the
  window ending at frame 3837, during the save load into world 5 room 14. Audibility is unknown.
- [#590](https://github.com/ShayVD/kh1-vita/issues/590) tracks the three watchdog stall reports
  during the menu pause at frame 65480. The menu continued presenting and gameplay resumed.
