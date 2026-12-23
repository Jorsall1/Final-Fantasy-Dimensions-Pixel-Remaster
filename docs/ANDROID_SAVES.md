# Android: updating without file access and keeping your save

You pressed **Play without it** when the game asked for file access. Your save is then only inside the app: you cannot copy it by hand, and it is deleted when the app is deleted. You can still move it to a safe place at any time.

## Move your save to a safe place

1. Close the game completely and open it again. It asks for file access at every start until you allow it.
2. Tap **Open the setting** and turn on **All files access** for the game. (Android 10 and older show a question instead: allow it.)
3. Go back to the game. It copies your save by itself to `Documents/FFD Pixel Remaster`.
4. Open that folder in a file manager and check that **`save.bin`** is there. Copy it somewhere else too, for example to your PC.

The game opens nothing but its own folder. If another save was already in it, the game goes on with the newer one and keeps the other in `backups`.

## Then update

Open the new APK and install it over the old app. Do not delete the app first.

**If Android says "App not installed"**, the new APK was signed with a different key than the app on your device:

1. Do the steps above first, and make sure that `save.bin` is in `Documents/FFD Pixel Remaster`.
2. Delete the app.
3. Install the new APK, start it and allow the file access. Your save is there.

> **Do not delete the app before you see `save.bin` in that folder.** Without it, your save is gone.

A normal update also works without file access: your save stays in the app. Only deleting the app removes it.

[Back to the front page](../README.md)
