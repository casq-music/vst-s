# Crystals Link

Ableton Live doesn't send MIDI to audio effects, so Crystals can't hear your keyboard directly.
Crystals Link fixes that:

1. Create a **MIDI track** and load **Crystals Link** as its instrument (it makes no sound).
2. Choose a channel (**Link 1-8**).
3. In **Crystals**, turn **MIDI** on and choose the same **Link** channel.
4. Play or use a MIDI clip: the notes become Crystals' resonator notes (the last chord stays until you play another).

**Glide**: the knob is shared with Crystals' Glide (TUNING): move either one and both change.

The window shows the notes being sent and whether a Crystals is listening on that channel.
Several Crystals can listen to different channels.

Technically, Link writes the notes to a small shared memory (a mapped temp file) that Crystals reads,
so it works even though they are separate plugins.
