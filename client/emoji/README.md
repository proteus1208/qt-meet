# Offline emoji artwork

Both QtMeet apps embed the same **noto128.rcc** resource via the common library. The resource contains individual, unmodified PNGs from [Noto Emoji v2.051](https://github.com/googlefonts/noto-emoji/tree/v2.051). The picker, reactions, message bubbles and last-message previews share the catalog coordinates in **client/qml/components/EmojiData.js**. Regional flags are included for existing messages and stay hidden from the picker. See **LICENSE.txt** for credits and license notices.

## Verify offline use

Run `ClientTests.exe offlineEmoji` in the build's bin folder. This standalone test starts no server and opens no sockets. It checks that all 3,786 built-in symbols resolve to the embedded image provider and decodes each tile. The `image://emoji/` prefix addresses an in-process Qt image provider. It never contacts an Internet host.

Standard emoji travel as Unicode text. Custom pictures added by an administrator are stored once in the local QtMeet server's catalog and supplied with account data. A message uses only the picture’s short code, such as `:teamface:`. The renderer rejects external picture URLs.

## Updating the artwork

Regular builds use the bundled resource with no download or Python dependency. To refresh the artwork, download the [source ZIP](https://github.com/googlefonts/noto-emoji/archive/refs/tags/v2.051.zip) and run the following from the repository root in a Qt development shell. Pass **--rcc** with the path to Qt’s resource compiler if it is outside PATH.

```powershell
python client/emoji/pack.py path/to/noto-emoji-2.051.zip
```

The packer reads existing catalog coordinates and copies each matching PNG verbatim. Rebuild the common library and client tests, then run the offline check again.
