# Friend Collab (v0.1, untested in game)

## Build the .geode file (free)
1. Create a GitHub repository and upload everything in this folder, including `.github`.
2. Open the Actions tab, wait for "Build mod", download the `friend-collab` artifact.
3. Put the `.geode` file into Geode's mods folder. Everyone installs the same file.
If the build fails, copy the red error lines to Claude.

## Start the server (one person)
    python server/server.py
- Same Wi-Fi: others use http://<your local IP>:8765
- Over the internet: run `cloudflared tunnel --url http://localhost:8765` and share the https address.
Keep the address and room code private. Anyone who has them can read and change the room.

## Play
1. Everyone creates a NEW empty level.
2. In the mod settings: server address, same room code, a DIFFERENT layer number each, enable sync.
3. Open the level. Build only on your layer. Others' work appears every few seconds.

## Limits
- Changes you make on another player's layer get overwritten.
- Level settings (song, start colors, speed) are not synced.
- Agree on separate group and color IDs.
- The server keeps data only while it runs; each level also saves normally.
- Big parts (thousands of objects) may stutter when they update.
- Turn sync off before opening any other level.
