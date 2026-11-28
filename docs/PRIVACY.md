# GB Solo Legacy — Privacy Policy

_Last updated: November 28, 2026_

GB Solo Legacy is a free, open-source launcher that runs Game Boy and Game Boy
Advance games you own, on Windows and Android.

## Cloud saves (WebDAV)

The optional **Cloud saves** feature stores your saves on **a WebDAV server you
choose** (for example your own Nextcloud, a NAS, or a storage provider). The
app sends to that server only:

- your game save files (`.sav`, `.rtc`);
- the trade file (`exchange.dat`) used by the in-app Exchange Room;
- a small `index.txt` listing those files.

They are stored in a `GBSoloLegacy` folder at the address you enter. Game ROMs
are never uploaded.

## What stays on your device

The server address, user name and password are stored only on your device, in
the app's save folder (`cloud.ini`). On Windows the password is encrypted with
your Windows account. **Options > Disconnect cloud server** forgets them.

## No developer server

The developer of GB Solo Legacy runs no server: no save, account information or
usage data is ever sent to the developer or to any third party other than the
WebDAV server you configure.
