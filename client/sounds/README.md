# Notification effects

The files msg_incoming.mp3, call_incoming.mp3 and call_outgoing.mp3 are unmodified
UI effects from [Telegram Desktop](https://github.com/telegramdesktop/tdesktop/tree/dev/Telegram/Resources/sounds).
The client bundles only the decoded 16-bit PCM WAV files for offline playback.
This avoids MP3 encoder delay and end-padding handling on every notification
and ringtone loop. To regenerate a cue from its original, use the bundled
FFmpeg with `ffmpeg -i msg_incoming.mp3 -map_metadata -1 -c:a pcm_s16le msg_incoming.wav`.
See the accompanying upstream LICENSE (GPLv3) for redistribution terms.
