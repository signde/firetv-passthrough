# Mono movie tracks (the player marks them as movie content) while audio plays to HDMI. 0: the same samples left
# and right, so the receiver's sound modes apply (Dolby Surround steers them to the center speaker). 1: the center
# channel of 5.1, the other channels silent, as a receiver plays a 1.0 track. Other mono always goes left and
# right. Change in Fire TV AV or here, then restart the player app.
MONO_MOVIE_CENTER=0

# Fire OS has one hi-res output. 0: a paused app keeps it, and the next app's stereo goes through Android's mixer. 1: a
# paused app gives it up when another app wants it, and skips up to about a quarter of a second when it plays again.
# Change in Fire TV AV or here, then reboot.
HIRES_HANDOFF=0
