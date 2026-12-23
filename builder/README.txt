FINAL FANTASY DIMENSIONS PIXEL REMASTER 1.0.1 - BUILDER FOR PC AND ANDROID

Makes the PC version from your own copy of the Android game, version 1.2.0,
and, if you tick a box, an Android version too.

NEW IN 1.0.1
  - An Android version (new), for playing with a controller.
  - Six languages, on the PC and on Android.
  - Shops use the whole window. On the airship, the party page opens with the hand on
    the character who asked to join.
  - Wide screens: no black corners in the prologue, forests reach the sides, no box in
    Barbara's flashback. New setting "Screen Shape": Full screen or 16:9.
  - Black squares on about 30 maps are filled (the original has them too).

WHAT YOU NEED
  - Windows 10 (version 1903 or newer) or Windows 11, about 500 MB of free space
    (750 MB with the Android version)
  - Final Fantasy Dimensions 1.2.0 installed on your Android phone or tablet

1. SAVE THE GAME FROM YOUR PHONE
  - Install "Vadhod APK Extractor" from the Google Play Store (free, no subscription).
  - Find Final Fantasy Dimensions in it and choose the BUNDLE option (base + splits).
  - You get one file of about 191 MB. If it is only about 4 MB, you saved the
    base part alone: do it again with the bundle option.
  - Copy that file to your PC (USB cable, Quick Share, Google Drive ...). Do not unzip it.

2. BUILD THE GAME
  - Unzip this whole download. Its files must stay together.
  - Start FFD-PC-Builder.exe and drop your file into the window. Two green ticks appear.
  - Choose where the game should go, press "Build the game", then "Play".

3. THE ANDROID VERSION (only if you want it)
  - YOU NEED A CONTROLLER: a clip-on or Bluetooth pad, or a handheld with built-in
    buttons. There are no touch controls. Android 8 or newer, 64-bit.
  - Tick "Also build the Android version (APK)" before you press the build button.
    The APK is put beside the game folder: FFD-pixel-remaster.apk, about 235 MB.
  - Copy it to your device, open it there and allow the installation. Android may warn
    about an unknown app, because it does not come from a store.
  - It installs beside the original game and does not replace it.
  - At the first start it asks for access to files. Your saves are then kept in
    Documents/FFD Pixel Remaster on the device, and stay there when the app is deleted.
  - Update: build again with a newer builder and open the new APK on the device. Do not
    delete the app first. Your saves stay.
  - Saves work on both: the file save.bin in the PC game's "save" folder is the same as
    save.bin in Documents/FFD Pixel Remaster. Copy only that file, with the game closed.

  YOUR SIGNING KEY
  - Android takes an update only when it is signed with the same key as the installed
    app. The builder makes a key for you with the first APK and uses it every time.
  - It is kept in your Windows profile:
    %APPDATA%\FFD Pixel Remaster Builder\android-signing-key.pem
  - Press "Back up the key..." and keep the copy in a safe place. Do not share it.
    On a new PC, drop the copy into the builder's window before you build.
  - An APK signed with another key (key lost, or built by somebody else) cannot update
    your app: Android refuses it. Then make sure that save.bin is in Documents/FFD Pixel
    Remaster, delete the app, install the new APK and allow the access to files again.

GOOD TO KNOW
  - Six languages: English, Japanese, French, Simplified Chinese, Traditional Chinese
    and Korean. In the game: Settings, Display tab, Language.
  - The two files base.apk and split_asset_pack.apk work as well, and so do .xapk and .apkm.
  - It works without internet and only reads your files; it never changes them.
  - A newer builder can update a game folder: choose that folder. Your saves are kept.
  - Windows may warn about an unknown program, because it is not signed.
  - Saves of the original Android game use the same save.bin format and can be moved over,
    but not easily: that app keeps them in private storage.

The Android game's data is not part of this builder; it comes from your files.
SDL2 (zlib licence, libsdl.org) is included.
Unofficial fan project, not connected with Square Enix. Final Fantasy Dimensions,
its art and its music belong to Square Enix.
