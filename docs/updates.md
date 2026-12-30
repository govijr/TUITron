# Updates

Apps made with TUItron Desktop can update themselves. A few seconds after starting, the app checks a feed you host. If
there's a newer version it downloads it in the background, checks its signature, and asks the user:

> **Draw Test 1.3.0 is ready to install.** You have 1.2.0.
> Faster startup.
> Restart now, or it will be installed when you quit.
>
> [Later] [Restart Now]

**Restart Now** swaps the new version in and opens it. **Later** installs it when the user quits. The app menu also
has **Check for Updates…** (on Windows it's in the menu behind the title bar's icon, or the tray icon's, and on
Ctrl+Shift+U), which always says what it found, including "You have the newest version".

Updates work on macOS (the `.app`), Linux (the AppImage) and Windows (the app's folder, whether it came from the
installer or the zip).

## Setting it up

1. Make a signing key once per app:

   ```bash
   tuitron keygen
   ```

   This writes the private key to `~/.tuitron/keys/<app id>.key`, readable only by you. It prints an `[update]` section
   holding the public key. Keep the private key secret and back it up. Apps only accept updates signed with it, so if
   you lose it, users have to reinstall by hand to get any later version.

2. Add that section to `tuitron.toml`, with the address where you'll host the feed:

   ```toml
   [update]
   feed = "https://example.com/myapp/feed.json"
   public_key = "XYbpS3/b5kek24iqJNmjsLswgi2WUJ0t9jfGaWzwzrA="
   check_on_start = true   # false: only from the menu
   ```

   The feed must use `https://`. `http://` is accepted only for `localhost` and `127.0.0.1`, for testing.

3. Ship the first version with this config, as usual (`tuitron package`).

## Releasing a new version

Raise `app.version`, then run:

```bash
tuitron release --notes "Faster startup."
```

This builds the app and makes `dist/update/MyApp-1.3.0-macos-arm64.tar.gz`. If `macos.notarize` is set, the app is
notarized and stapled first. It signs the archive and writes `dist/update/feed.json`. Upload both to the feed's
folder, **the feed last**, so it never points at a file that isn't there yet. Any static host works: GitHub Releases,
S3, a web server. Pass `--url` if the archives live somewhere other than the feed's folder.

To ship for several platforms, run `tuitron release` on each one into the same `dist/update` folder, or merge the
feeds. Each run adds its platform to a feed for the same version.

In CI, put the key file's last line in a secret named `TUITRON_UPDATE_KEY`, or pass `--key FILE`.

## The feed

```json
{
  "version": "1.3.0",
  "notes": "Faster startup.",
  "date": "2026-12-13T10:00:00Z",
  "platforms": {
    "macos-arm64": {"url": "https://example.com/myapp/MyApp-1.3.0-macos-arm64.tar.gz", "signature": "…", "size": 9123456},
    "linux-x86_64": {"url": "…", "signature": "…", "size": 8123456}
  }
}
```

The platforms are `macos-arm64`, `macos-x86_64`, `linux-x86_64`, `linux-arm64` and
`windows-x86_64`. Versions are compared part by part
as numbers (1.10 is after 1.9), and a pre-release such as `1.3.0-beta.1` comes before `1.3.0`.

## What keeps it safe

- **Every archive is signed** with Ed25519. The signature covers the archive's bytes plus the app's id, the version
  and the platform. An app refuses an archive that:
  - was signed with another key,
  - is offered as a version or platform it wasn't made for (so an old release can't be passed off as a new one),
  - was made for another app.

  The feed itself isn't signed. Whoever controls it can at most withhold updates.
- **Nothing is unpacked before its signature checks out.** The download is capped at the size the feed gives, and
  downloads go over `https` only. Redirects are followed only to other `https` addresses, as GitHub Releases needs.
- **The swap is two renames on the same disk.** If the second one fails, the old version is put back. The new
  version is unpacked beside the app, in a hidden `.Name.app.update` folder that's removed afterwards.
- **On Windows it's a few renames.** A running program's folder can't be renamed there, but its files can. The old ones are
  moved into a hidden folder beside them and the new ones take their places. If any can't be moved, they all go back. The
  next start deletes the old ones.

## When it can't update

- If the folder the app is in can't be written to, the check says so before downloading anything.
- macOS runs apps opened straight from Downloads from a read-only copy. Moving the app to Applications fixes that.
- Apps built with `tuitron build` and run from `dist/` on a Mac, and Linux app folders, don't update themselves. Use
  the menu's Check for Updates to see the reason.
- On Windows, everything the app came with is replaced, its `app` folder included. Keep the user's files somewhere else, such
  as `%APPDATA%`. Files with other names beside the `.exe` are left alone. An update that's waiting isn't installed while the
  user is signing out, as Windows may end the app halfway; it's offered again next time.
- Background checks that fail stay quiet; they are written to the host's standard error.
