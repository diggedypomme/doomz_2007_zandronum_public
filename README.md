# Zandronum, modified for DoomZ (testing only)

This is the source of **[Zandronum](https://zandronum.com)**, the multiplayer Doom source port, with some experimental changes made for the DoomZ project.

> **This is a testing branch, not a release.**
> - It is **unofficial**: it is not made, endorsed or supported by the Zandronum team. Please do not report problems with these builds to them.
> - For normal play, get Zandronum from [zandronum.com](https://zandronum.com).
> - Things here are experimental, may be broken, and can change or be removed without notice.
> - The builds have no sound.

## What is in here

The engine only. There are no DoomZ maps, packs or scripts, and no Doom game data: you need your own `doom2.wad` (or Freedoom) to run it.

| Path | What it is |
|---|---|
| `engine/` | The full engine source (based on Zandronum 3.3-alpha) |
| `ENGINE_CHANGES.md` | What was changed, commit by commit |
| `.github/workflows/` | Hosted builds for Windows and Mac |

## What was changed

The history is kept. It starts at the tag `zandronum-import` (an imported Zandronum source archive; the exact upstream revision is not recorded) and every commit after it is a change made here. To see them all:

```
git log zandronum-import..combined-engine
git diff zandronum-import combined-engine
```

The paths in those commits have no `engine/` prefix, because they were made before the source moved into that folder.

## Building

Builds are under the **Actions** tab. Downloading them needs a GitHub account.

- **Windows:** the `build-windows` workflow. Locally: CMake and Ninja with Visual Studio and a vcpkg static x64 set (OpenSSL, zstd), with `-DNO_SOUND=ON`; targets `zdoom pk3 skulltag_actors_pk3`. For sound, leave that option off and supply FMOD Ex and Opus yourself.
- **Mac:** the `build-mac` workflow. Intel only. It compiles, but it has not been run on a Mac and does not yet include the libraries it needs.

For multiplayer, server and client should be built from the same commit and use the same `zandronum.pk3`.

## Licences

The engine keeps Zandronum's and ZDoom's licences: see `engine/LICENSE.txt` and `engine/docs/`. Parts are not GPL compatible and restrict commercial use. FMOD Ex is not included and has its own licence.
