# doomz_2007_zandronum_public

The engine used by DoomZ: Zandronum (3.3-alpha) with our changes. The game itself (maps, packs, scripts) is not in this repository yet.

## Layout

| Path | What it is |
|---|---|
| `engine/` | The full engine source, ready to build |
| `ENGINE_CHANGES.md` | What was changed, commit by commit |
| `.github/workflows/` | Hosted builds for Windows and Mac |

## What is ours

The history of `engine/` is kept. It starts at the tag `zandronum-import` (an imported Zandronum source archive; the exact upstream revision is not recorded) and every commit after it is a change of ours. To see all of them:

```
git log zandronum-import..combined-engine
git diff zandronum-import combined-engine
```

(The paths in those commits have no `engine/` prefix, because they were made before the source moved into this folder. Changes made from now on should be committed under `engine/`.)

## Building

- **Windows:** run the `build-windows` workflow, or locally use CMake and Ninja with Visual Studio and a vcpkg static x64 set (OpenSSL, zstd). The target list is `zdoom pk3 skulltag_actors_pk3`. With `-DNO_SOUND=ON` it needs no FMOD; for sound, leave that off and supply FMOD Ex and Opus.
- **Mac:** run the `build-mac` workflow. It is an Intel build without sound. It compiles, but it has not been run on a Mac and does not yet carry its libraries with it.

## Playing together across builds

Server and client must be built from the same commit of `engine/`, and should use the same `zandronum.pk3` file.

## Licences

The engine keeps Zandronum's and ZDoom's licences: see `engine/LICENSE.txt` and `engine/docs/`. Parts are not GPL compatible and restrict commercial use. FMOD Ex is not included and has its own licence.
