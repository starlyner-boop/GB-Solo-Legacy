# GB Solo Legacy — Privacy Policy

_Last updated: November 28, 2026_

GB Solo Legacy is a free, open-source launcher that runs Game Boy and Game Boy
Advance games you own, on Windows and Android. This page explains what happens
to your data when you use its optional **Cloud saves (Google Drive)** feature.

## What the app accesses

When you choose **Options → Cloud saves → Connect**, you sign in with your
Google account and grant the app the `drive.file` permission. With it, the app
can only see and change **the files it created itself** in your Google Drive.
It cannot read, list or modify any other file in your Drive.

The app creates one folder named **GB Solo Legacy** in your Drive and stores
in it:

- your game save files (`.sav`, `.rtc`);
- the trade file (`exchange.dat`) used by the in-app Exchange Room.

Game ROMs are never uploaded.

## Where your data goes

Your saves go **directly from your device to your own Google Drive**. The
developer of GB Solo Legacy runs no server: no save, account information or
usage data is ever sent to the developer or to any third party.

The sign-in token is stored only on your device (in the app's save folder,
`cloud.ini`) so that the app can keep syncing without asking you to sign in
again.

## How to stop sharing

- In the app: **Options → Disconnect Google Drive** removes the token from your device.
- In your Google account: revoke access at
  <https://myaccount.google.com/permissions>.
- Your saves stay in the **GB Solo Legacy** folder of your Drive until you
  delete it.

## Google API Services User Data Policy

GB Solo Legacy's use and transfer of information received from Google APIs
adheres to the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy),
including the Limited Use requirements.

## Contact

Questions: open an issue at <https://github.com/starlyner-boop/GB-Solo-Legacy/issues>.
