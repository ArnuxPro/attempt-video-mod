# Attempt Video (Geode mod)
Plays an MP4 every N attempts. Windows only.

## Build
1. Install Geode CLI + SDK: https://docs.geode-sdk.org/getting-started/
2. `geode build` in this folder -> produces yourname.attempt-video.geode
3. Drop the .geode file into your GD `geode/mods` folder (or install via Geode's mod menu).

No local toolchain? Push this folder to a GitHub repo; the included Action builds the .geode for you
(Actions tab -> latest run -> Artifacts).

## Use
Geode -> mods -> Attempt Video -> Settings: pick the MP4, set the attempt interval, set the volume.
Press ESC to skip the video.
