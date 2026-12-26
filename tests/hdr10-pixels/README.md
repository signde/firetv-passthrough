# Which bits reach the HDMI output

`pixcap.sh` reads single pixels at the end of the HDMI transmitter's colour stage (`VP_CMS_CSC1_PIXCAP_OUT`, 0x0DD0 to 0x0DDD),
behind the three places where the driver cuts bits for 4:4:4 8 bit. It uses the driver's own `rh` and `wh` debug commands and
installs nothing. After that point come only the output mapping, an output mask that the driver sets to 0, and the packing.

The capture registers are named in Amazon's source but not described. Found by trying: set pixel and line, write 1 to
0x0DD1, wait for one picture, read Y, Cb and Cr. The values have 12 bits. In 4:2:2 the Cr register holds Cb on even
pixels and Cr on odd ones.

1. Play *HDR10 Black Level Test 2* (from `tests/dv-black/` in #15) from the start. It has patches at every 10-bit value from 64 to 103.
2. On the Cube, as root: `sh pixcap.sh /data/local/tmp/on.txt`. About 35 seconds. It stops if HDR10 isn't playing.
3. On the PC: `python read_pixcap.py on.txt`

The reader refuses a recording that is cut off, misses pixels or values, has captures that did not finish, wasn't made
during HDR10, or in which the signal, the HDMI mode or the helper's state changed.

Results on a Cube 3 (PS7718.5826N) are in the description of #14.
