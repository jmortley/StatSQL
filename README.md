# StatSQL

Server-side stats mutator for Unreal Tournament 4 (UE 4.15, release build 3525360).

StatSQL collects every match on the dedicated server. When the match ends it can

- send the match to a stats backend over HTTP (the default, to `https://ut4stats.com`),
- save the match as one JSON file on the server,
- write the match's player stats to the game's own SQLite database, `Saved/Mods.db`,

or any combination of the three.

It runs on the server only; nothing is downloaded by clients. It has **no dependency on any
other plugin** (it needs neither NetcodePlus nor ServerShield) and works in every game mode
derived from `AUTGameMode`, including free-for-all Deathmatch.

Contents:

- [Install](#install)
- [Configuration](#configuration)
- [Match files](#match-files)
- [Game database (Mods.db)](#game-database-modsdb)
- [What is recorded](#what-is-recorded)
- [Wire protocol](#wire-protocol) (for people writing their own backend)
- [Log lines](#log-lines)
- [Building and testing](#building-and-testing)

## Install

1. Put the plugin folder in your server's `UnrealTournament/Plugins/` directory:

   ```
   UnrealTournament/Plugins/StatSQL/StatSQL.uplugin
   UnrealTournament/Plugins/StatSQL/Binaries/Win64/UE4Server-StatSQL-Win64-Shipping.dll      (Windows)
   UnrealTournament/Plugins/StatSQL/Binaries/Linux/libUE4Server-StatSQL-Linux-Shipping.so    (Linux)
   ```

2. Add the mutator. For every match on the server, in `Game.ini`:

   ```ini
   [/Script/UnrealTournament.UTGameMode]
   ConfigMutators=MutStatSQL
   ```

   or for one ruleset only, add `?mutator=MutStatSQL` to its game options. Use one or the
   other, not both. The short class name is enough.

3. Configure it in `UnrealTournament/Saved/Config/Mod.ini` (see below) and restart the server.

## Configuration

Settings come from `UnrealTournament/Saved/Config/Mod.ini`, section `[UTPUGS_STATS]`, and
from options on the match URL (a ruleset's game options, or the server command line).

```ini
[UTPUGS_STATS]
Key=your-api-key
Url=https://stats.example.com
ServerName=My Hub
SendStats=true
SaveMatchJson=false
SaveMatchDb=false
AllowNameChange=true
```

| Mod.ini key | URL option | Default | Meaning |
|---|---|---|---|
| `Url` | `?StatSQLUrl=` | `https://ut4stats.com` | Base URL of the stats backend. Endpoint paths are appended to it. |
| `Key` | `?StatSQLKey=` | *(none)* | API key. Sent as the header `Authorization: Token <Key>`. With no key the header is left out. |
| `SendStats` | `?StatSQLEnabled=` | `true` | Send each finished match to the backend over HTTP. |
| `SaveMatchJson` | `?StatSQLSaveMatchJson=` | `false` | Save each finished match as a JSON file under `Saved/StatSQL/Matches/`. |
| `SaveMatchDb` | `?StatSQLSaveMatchDb=` | `false` | Write each finished match's player stats to the game database, `Saved/Mods.db`. |
| `ServerName` | | the server name from `Game.ini` | Server name reported with each match. |
| `AllowNameChange` | | `true` | Lets players use `mutate setname <name>` (2 to 24 characters, one change per minute, word filter). |
| `Debug` | | `false` | Read and logged at startup. It has no other effect at present. |
| | `?PugId=` | *(none)* | Numeric id set by a PUG bot. Passed through to the backend in `gameoptions`. |

### Precedence

For each setting, the first of these that is present wins:

1. the option on the match URL,
2. the key in `Mod.ini`,
3. the built-in default.

So `?StatSQLUrl=` beats `Url=`, which beats `https://ut4stats.com`. If `Mod.ini` or its
`[UTPUGS_STATS]` section is missing, the server logs a warning and uses the defaults plus
whatever is on the URL.

An option on the URL with an empty value counts as absent, and so does an empty `Url`, `Key`
or `ServerName` in `Mod.ini`. Booleans accept `true`/`false`, `yes`/`no`, `on`/`off` and
`1`/`0`; always give them a value, because an empty boolean key in `Mod.ini` reads as
`false`.

### Where the match goes

The three outputs are switched independently:

| Setting | Output | Holds |
|---|---|---|
| `SendStats` (default `true`) | HTTP upload to the backend | Everything |
| `SaveMatchJson` | One file per match in `Saved/StatSQL/Matches/` | Everything the upload sends |
| `SaveMatchDb` | Rows in `Saved/Mods.db` | The match and the per-player stats; no kill feed, damage feed or timeline |

- With `SendStats=false` the server makes no HTTP request at all. `SendStats=false` with
  `SaveMatchJson=true` or `SaveMatchDb=true` is a local-only setup.
- With all three off, nothing is collected.
- The file and the database rows are written first, so they exist even if the upload fails.

### Notes on `Url`

- Write it with its scheme: `Url=https://stats.example.com`. Quotes are optional:
  `Url="https://stats.example.com"` means the same.
- A trailing slash is removed, so `https://stats.example.com/` and
  `https://stats.example.com` are the same base. A base with a path works too:
  `Url=https://example.com/ut4` sends to `https://example.com/ut4/json_entry/` and so on.
- In an unquoted value, anything after the first blank is ignored, so a trailing comment is
  fine: `Url=https://stats.example.com ; test backend`.
- The server warns at startup if the URL does not begin with `http://` or `https://`.
- Do not put secrets in the URL. The URL is written to the server log; the key never is.

### Notes on `Key`

- The key is only ever sent as an HTTP header. It is not written to the log (the log says
  `Key: SET` or `Key: NOT SET`) and it is not written to match files.
- Keep keys to letters, digits, `-` and `_`. UE 4.15 reads an unquoted `//` in an ini value
  as the start of a comment, and `?` separates options on a URL.

## Match files

With `SaveMatchJson=true` every finished match is saved as one file:

```
UnrealTournament/Saved/StatSQL/Matches/<match_id>.json
```

- `<match_id>` is `<UTC date>-<UTC time>_<map>_<8 hex digits>`, for example
  `20261208-153012_DM-Chill_1a2b3c4d`. The random part keeps names unique when several hub
  instances share one `Saved` folder and finish in the same second. Characters in the map
  name other than letters, digits, `-` and `_` become `_`. With `SaveMatchDb` on as well, the
  match's rows in `Mods.db` carry the same id.
- The file is written as `<match_id>.json.tmp` and then renamed, so a `*.json` file is always
  complete. A program watching the folder can read any `*.json` file as soon as it appears.
- UTF-8, no byte order mark, no line breaks.
- The file is written once, on the game thread, when the match ends.
- The plugin never deletes these files. Prune or archive them yourself.
- No HTTP header is recorded, so the API key is not in the file. Neither is the base URL.

### Format

The file holds the same requests the server would send to a backend, in the same order,
with the same bodies:

```json
{
  "format": "statsql-match",
  "version": 1,
  "match_id": "20261208-153012_DM-Chill_1a2b3c4d",
  "ended_utc": "2026-12-08T15:30:12.345Z",
  "gamemode": "UTDMGameMode",
  "gamemap": "DM-Chill",
  "servername": "My Hub",
  "player_count": 2,
  "requests": [
    { "path": "/json_entry/", "body": { "request": "insert_match", "gamemode": "UTDMGameMode", "gamemap": "DM-Chill", "servername": "My Hub" } },
    { "path": "/json_entry/", "body": { "request": "insert_player", "playerid": "aaaa", "playername": "Alpha" } },
    { "path": "/json_entry/", "body": { "request": "insert_matchstats", "matchid": "20261208-153012_DM-Chill_1a2b3c4d", "playerid": "aaaa", "score": 12, "team": "", "team_index": -1 } },
    { "path": "/kill_feed_utpugs/20261208-153012_DM-Chill_1a2b3c4d/", "body": { "kill_feed_utpugs": [] } },
    { "path": "/json_entry/", "body": { "request": "update_match", "matchid": "20261208-153012_DM-Chill_1a2b3c4d", "team_scores": [] } }
  ]
}
```

(The example is shortened: bodies are cut down and most requests are left out.)

Every entry of `requests` is an HTTP `POST` of `body` to `path`. The paths and bodies are
described under [Wire protocol](#wire-protocol). Two things differ from a live upload:

- A live upload gets its match id from the backend's answer to `insert_match`. The file
  cannot, so it uses `match_id` wherever the backend's id would go: in the `matchid` field
  of the bodies and in the paths that contain the id.
- Bodies are stored as JSON objects, not as text.

If you read the files directly, you can ignore `path` and switch on `body.request` (the kill
feed and the damage feed have no `request` field; recognise them by their single key,
`kill_feed_utpugs` or `damage_feed_utpugs`).

A reader should check `format` and `version`, and ignore fields it does not know: new fields
may be added without a version change. `version` changes only if existing fields change
meaning.

### Replaying a file to a backend

1. `POST` the body of the first request (`insert_match`) to `<base URL>/json_entry/` and take
   `matchid` from the answer.
2. For every later request, replace the file's `match_id` with that `matchid` in `path` and in
   `body.matchid` (where the body has one), then `POST` the body to `<base URL><path>`.

Send them in order, with the same headers the server uses.

When `SendStats` and `SaveMatchJson` are both on, the same match is uploaded and saved. The
file does not record the id the backend gave the live upload, so replaying it to the same
backend adds the match a second time. Replay only the matches whose upload failed (the
server log says which, see [Log lines](#log-lines)).

## Game database (Mods.db)

With `SaveMatchDb=true` the stats of every finished match are also written to the game's own
SQLite database:

```
UnrealTournament/Saved/Mods.db
```

Open it with any SQLite tool. Nothing has to be parsed: every stat is a column.

- Dedicated servers only. Other builds of the game have no database; there the server logs
  `Match NOT saved to the game database`.
- One match is one transaction: either all of its rows are written or none.
- `Mods.db` belongs to the game. It is shared with other mods and with every hub instance
  that uses the same `Saved` folder. StatSQL only touches tables whose names begin with
  `StatSQL_`.
- The plugin never deletes rows.

### Tables

| Table | Rows per match | Columns come from |
|---|---|---|
| `StatSQL_Match` | 1 | `ended_utc`, `player_count`, and the fields of `insert_match` and `update_match` |
| `StatSQL_Player` | 1 per player | `insert_player`: the name the player had in that match |
| `StatSQL_MatchStats` | 1 per player | `insert_matchstats`: score, kills, deaths, team, damage, multi kills, sprees |
| `StatSQL_ItemStats` | 1 per player | `insert_item` |
| `StatSQL_WeaponStats` | 1 per player | `insert_weapon`: kills and deaths per weapon |
| `StatSQL_AccuracyStats` | 1 per player | `insert_accuracy`: shots and hits per weapon |
| `StatSQL_MovementStats` | 1 per player | `insert_movement` |
| `StatSQL_FlagStats` | 1 per player, flag modes only | `insert_flag_stats` |

- Every table starts with `match_id`. It is the same id the match file uses (see
  [Match files](#match-files)), so with both options on, a file and its rows can be matched
  up. The per-player tables also have `playerid`.
- Every other column is named after the request field it holds and holds the same value. The
  fields are listed under [Wire protocol](#wire-protocol). `request` and `matchid` are not
  stored.
- Columns have no declared type. SQLite stores each value with its own type: whole numbers as
  integers, fractions as reals, text as text. A field that is `null` in the request is `NULL`.
- Two fields of `update_match` are not single values and are stored as JSON text:
  `team_scores` and `map_bounds`.
- Player names are stored exactly, non-ASCII characters included.
- If a later version of the plugin adds a field, the column is added to the existing table.
  Older rows have `NULL` there.

Not stored: the kill feed, the damage feed, the timeline and the map picture. Use the match
file or the upload for those; [Memory on Epic's server build](#memory-on-epics-server-build)
says why. Damage is therefore one total per player per match (`damage` in
`StatSQL_MatchStats`), not split by weapon.

### Examples

```sql
-- Scoreboard of the latest match
SELECT p.playername, s.score, s.kills, s.deaths, s.damage
FROM StatSQL_MatchStats s
JOIN StatSQL_Player p ON p.match_id = s.match_id AND p.playerid = s.playerid
WHERE s.match_id = (SELECT match_id FROM StatSQL_Match ORDER BY ended_utc DESC LIMIT 1)
ORDER BY s.score DESC;

-- Rocket accuracy per player over all matches
SELECT playerid, SUM(RocketHits) * 100.0 / SUM(RocketShots) AS rocket_accuracy
FROM StatSQL_AccuracyStats
GROUP BY playerid
HAVING SUM(RocketShots) > 0;
```

### Reading the database while the server runs

Other programs can read the file while the server is using it. Keep your reads short. The
server waits up to five seconds for a lock, on the game thread, when it starts writing a
match and again when it commits. A program that holds the file can therefore freeze the
server for up to ten seconds when a match ends. If the lock is still held after the wait, the
server gives up on that match's rows and logs an error. (StatSQL sets this five-second wait
on the game's database connection, so it applies to other mods using `Mods.db` in the same
server process too.)

Do not copy `Mods.db` with a plain file copy while the server is running. Use the `.backup`
command of the `sqlite3` tool.

### Memory on Epic's server build

The game's database call never releases a statement once it has run it. That is in the game
itself, not in this plugin, and it applies to every mod that writes to `Mods.db`. Each match
written therefore leaves some memory behind until the server process exits: about 75 KB for a
10-player match and about 125 KB for 16 players, measured with the SQLite 3.17.0 library the
game is built with. A hub instance exits after its match, so nothing accumulates there. A
dedicated server that stays up gains roughly 8 MB per 100 matches.

This is why only the per-player stats go into the database. The kill feed, damage feed and
timeline are thousands of rows a match and would leave megabytes behind each time.

If you build the server yourself, the fix is one line in
`UnrealTournament/Source/UnrealTournament/Private/UTGameInstance.cpp`: call
`sqlite3_finalize(DatabaseStatement);` in `UUTGameInstance::ExecDatabaseCommand`, after the
loop that steps the statement.

## What is recorded

- **Players.** Only human players with an account id (`StatsID`) are recorded. Bots,
  spectators and players without an id are skipped. If a match ends with no recorded
  player, nothing is sent, no file is written and no database rows are written.
- **Free-for-all.** In a match without teams, a player's `team` is `""` and `team_index`
  is `-1`. In `update_match`, `team_scores` is an empty list, `redscore` and `bluescore`
  are `null`, and the red and blue totals are `0`. The winner is the player with the highest
  `score`.
- **Teams.** Team index 0 is `Red`, 1 is `Blue`, 2 is `Green`, 3 is `Yellow`.
- **Flag stats** are only produced when the game mode's class name contains `CTF` or
  `FlagRun`.
- **Leaving and rejoining.** A player who leaves during a match is recorded as they were
  when they left. If they come back, most of what they do afterwards (score, accuracy,
  weapon, movement and item stats) is not added.
- Collection runs from the moment the match goes in progress to the moment it ends. A match
  that is abandoned before it ends is not recorded.

## Wire protocol

This is what the server sends, for anyone writing their own backend. It is defined by
`Source/Private/StatSQLTypes.cpp` (the bodies) and `Source/Private/MutStatSQL.cpp` (the
order, the headers and the error handling).

### Basics

- Every request goes to `<base URL><path>`.
- Headers: `Content-Type: application/json`, and `Authorization: Token <Key>` when a key is
  set. There is no other authentication.
- Bodies are UTF-8 JSON. Every number is written as a JSON number with up to 17 significant
  digits, so whole numbers arrive as `12` and fractions as, for example,
  `0.10000000149011612`.
- **Success is any status from 200 to 206.** Anything else, or no answer, is a failure.
  Answer with a 4xx or 5xx status when you reject a request: an error message with status
  200 counts as success.
- A failed request is sent again after 1, 2 and 4 seconds (four attempts in all).
- If `insert_match` still fails, the upload stops. If any other request still fails, the
  server logs it and carries on with the next one.
- Requests are sent one at a time, each after the previous one has been answered.
- The answer body is ignored for every request except `insert_match`.

### Order of requests

"Per player" means one request for each recorded player.

| # | Method and path | `request` field | Sent |
|---|---|---|---|
| 1 | `POST /json_entry/` | `insert_match` | once |
| 2 | `POST /json_entry/` | `insert_player` | per player |
| 3 | `POST /json_entry/` | `insert_matchstats` | per player |
| 4 | `POST /json_entry/` | `insert_item` | per player |
| 5 | `POST /weapon_entry/` | `insert_weapon` | per player |
| 6 | `POST /weapon_entry/` | `insert_accuracy` | per player |
| 7 | `POST /movement_entry/` | `insert_movement` | per player |
| 8 | `POST /flag_entry/` | `insert_flag_stats` | per player, CTF and FlagRun modes only |
| 9 | `POST /kill_feed_utpugs/<matchid>/` | *(none)* | once, if there was a kill or a suicide |
| 10 | `POST /damage_feed_utpugs/<matchid>/` | *(none)* | once, if any damage was logged |
| 11 | `POST /timeline_entry/<matchid>/` | `insert_timeline` | once, if there is any event |
| 12 | `POST /json_entry/` | `update_match` | once |

All requests of one kind are sent before the next kind starts: every `insert_player`, then
every `insert_matchstats`, and so on.

### 1. `insert_match`

```json
{ "request": "insert_match", "gamemode": "UTDMGameMode", "gamemap": "DM-Chill", "servername": "My Hub" }
```

`gamemode` is the class name of the game mode (a Blueprint mode ends in `_C`). `servername`
can be empty.

**The answer must be a JSON object with a `matchid`:**

```json
{ "matchid": 1234 }
```

- `matchid` may be a number or a string. A number must be a whole number below
  2,147,483,648. If your ids are larger, or are not numbers, send them as a string that is
  not purely numeric, for example `"m-9f2c41"`.
- The id is placed in URL paths as it is, so use only characters that are safe there.
- From here on the server sends the id back as a **string**, whatever type you answered with.
- If the answer has no `matchid`, the server carries on with an empty id. Always send one.

### 2. `insert_player`

```json
{ "request": "insert_player", "playerid": "<StatsID>", "playername": "Alpha" }
```

`playerid` is the player's account id. It identifies the player in every later request.

### 3. `insert_matchstats`

Fields: `request`, `matchid`, `playerid`, `score`, `kills`, `deaths`, `ping`, `team`,
`team_index`, `damage`, `multi0` to `multi4`, `spree0` to `spree4`.

- `team` is `"Red"`, `"Blue"`, `"Green"`, `"Yellow"` or `""`; `team_index` is `0` to `3`, or
  `-1` for no team.
- `multi0` to `multi3` count multi-kills by level, lowest first; `multi4` is always `0`.
- `damage` is the player's damage total for the whole match, all weapons together: the larger
  of the game's own counter for that player and the plugin's count of damage dealt to other
  players. No request splits damage by weapon; the damage feed (request 10) has the single
  hits, each with its weapon.
- `spree0` to `spree4` count killing sprees by level, lowest first.

### 4. `insert_item`

Fields: `request`, `matchid`, `playerid`, `vest`, `pads`, `helmet`, `belt`, `udmgcount`,
`udmgtime`, `siphoncount`, `healingdone`.

`vest`, `pads`, `helmet`, `belt` and `udmgcount` are pickup counts; `udmgtime` is how long
the player held UDamage. `siphoncount` and `healingdone` are `0` outside the game modes that
have them.

### 5. `insert_weapon`

Fields: `request`, `matchid`, `playerid`, then kills with a weapon and deaths to it:

`HeadshotKills`, `HeadshotDeaths`, `SniperKills`, `SniperDeaths`, `ComboKills`,
`ComboDeaths`, `CoreKills`, `CoreDeaths`, `BeamKills`, `BeamDeaths`, `HammerKills`,
`HammerDeaths`, `EnforcerKills`, `EnforcerDeaths`, `BioKills`, `BioDeaths`, `LinkKills`,
`LinkDeaths`, `LinkBeamKills`, `LinkBeamDeaths`, `MinigunKills`, `MinigunDeaths`,
`MinigunShardKills`, `MinigunShardDeaths`, `FlakShardKills`, `FlakShardDeaths`,
`FlakShellKills`, `FlakShellDeaths`, `FlakShreds`, `RocketKills`, `RocketDeaths`, `AirRox`,
`LightningSKills`, `LightningSDeaths`, `LightningPKills`, `LightningPDeaths`,
`LightningRifleHeadshotKills`, `LightningRifleHeadshotDeaths`, `RedeemerKills`,
`RedeemerDeaths`, `TelefragKills`, `TeleFragDeaths`.

Note the spelling of the last one: `TeleFragDeaths`, with a capital F.

### 6. `insert_accuracy`

Fields: `request`, `matchid`, `playerid`, then shots fired and shots that hit:

`SniperShots`, `SniperHits`, `ShockShots`, `ShockHits`, `InstagibShots`, `InstagibHits`,
`EnforcerShots`, `EnforcerHits`, `BioRifleShots`, `BioRifleHits`, `LinkShots`, `LinkHits`,
`MinigunShots`, `MinigunHits`, `FlakShots`, `FlakHits`, `RocketShots`, `RocketHits`,
`LightningRifleShots`, `LightningRifleHits`.

### 7. `insert_movement`

Fields: `request`, `matchid`, `playerid`, `RunDist`, `InAirDist`, `TranslocDist`,
`NumDodges`, `NumWallDodges`, `NumJumps`, `NumFloorSlides`, `NumWallRuns`, `SlideDist`,
`NumImpactJumps`, `WallRunDist`. Distances are in Unreal units.

### 8. `insert_flag_stats`

Fields: `request`, `matchid`, `playerid`, `FlagCaps`, `FlagReturns`, `FlagAssists`,
`FlagHeldDeny`, `FlagHeldDenyTime`, `FlagReturnPoints`, `CarryAssists`, `CarryAssistPoints`,
`FlagCapPoints`, `DefendAssist`, `DefendAssistPoints`, `ReturnAssist`, `ReturnAssistPoints`,
`EnemyFCDamage`, `FCKills`, `FCKillsPoints`, `FlagSupportKills`, `RegularKillPoints`,
`FlagGrabs`, `AttackerScore`, `DefenderScore`.

### 9. Kill feed

The match id is in the path. The body has one key:

```json
{ "kill_feed_utpugs": [
  { "killer_id": "aaaa", "killed_id": "bbbb", "damage_type": "UTDmgType_Rocket",
    "time_stamp": 42.5, "killer_name": "Alpha", "killed_name": "Bravo",
    "kill_distance": 812.4, "killer_team": "", "killed_team": "" }
] }
```

- One entry per kill and per suicide. In a suicide `killer_id` and `killed_id` are equal.
- An id is empty when that side is a bot or the world. Entries where both would be empty are
  left out.
- `damage_type` is the class name of the damage type. `time_stamp` is seconds into the match.

### 10. Damage feed

The match id is in the path. The body has one key:

```json
{ "damage_feed_utpugs": [
  { "attacker_id": "aaaa", "victim_id": "bbbb", "damage_type": "Rocket", "damage_amount": 55 }
] }
```

One entry for every hit by one recorded player on another. This is the largest request of a
match. `damage_type` is a short name where the plugin knows the weapon (`Rocket`,
`ShockCombo`, `SniperHeadshot`, `FlakShard`, `LightningRiflePrimary`, and so on) and the
class name of the damage type otherwise.

### 11. `insert_timeline`

The match id is in the path and in the body:

```json
{ "request": "insert_timeline", "matchid": "1234", "events": [
  { "match_seconds": 42.5, "real_time_seconds": 318.2, "period": 0, "event_type": "kill",
    "actor_id": "aaaa", "target_id": "bbbb", "detail": "UTDmgType_Rocket",
    "killer_name": "Alpha", "killed_name": "Bravo", "kill_distance": 812.4,
    "killer_location": "120,-340,88", "killed_location": "880,-610,92",
    "victim_damage_done": 310, "victim_health": 0 }
] }
```

Every event has `match_seconds`, `real_time_seconds`, `period` and `event_type`. The other
fields are present only when they have a value.

| `event_type` | Extra fields |
|---|---|
| `kill`, `suicide` | `actor_id` (killer), `target_id` (killed), `detail` (damage type class name), `killer_name`, `killed_name`, `kill_distance`, `killer_location`, `killed_location`, `killer_team`, `killed_team`, `victim_damage_done`, `victim_health`, `killer_last_volume`, `killed_last_volume`, `console_death_message` |
| `overtime` | none |
| `flag_grab`, `flag_cap`, `flag_return`, `flag_deny`, `flag_drop` | `actor_id`, `actor_location` |
| `flag_carry` | `actor_id`, `detail` and `result` (how the carry ended), `carrier_name`, `team`, `route` (a list of `{ "t": <match seconds>, "pos": "X,Y,Z" }`) |
| `ace`, `dark_horse`, `clutch` | `actor_id`, and `detail` such as `1v3` for the last two. Sent only by game modes that raise these events. |

- Locations are text, `"X,Y,Z"`, in Unreal units.
- `period` is `0` for regulation and higher for a second half or overtime.
- `flag_carry` events come after all the others, not in time order, and their
  `real_time_seconds` is `0`.

### 12. `update_match`

```json
{ "request": "update_match", "matchid": "1234",
  "redkills": 0, "bluekills": 0, "redscore": null, "bluescore": null,
  "reddeaths": 0, "bluedeaths": 0, "reddamage": 0, "bluedamage": 0,
  "gameoptions": "TimeLimit=600?GoalScore=0?MaxPlayers=8?mutator=MutStatSQL",
  "team_scores": [],
  "map_bounds": { "min_x": -4000, "min_y": -3500, "min_z": -200,
                  "max_x": 4000, "max_y": 3500, "max_z": 900, "map_size": 1024 } }
```

- `team_scores` has one entry per team, lowest index first:
  `{ "id": 0, "name": "Red", "score": 3, "kills": 40, "deaths": 38, "damage": 5120 }`.
  `score` is `null` when the game gave that team no final score. The list is empty in a
  free-for-all.
- `redscore` and `bluescore` are the final scores of teams 0 and 1, or `null` when the match
  has no such team. The other `red...` and `blue...` fields are totals over those teams'
  players.
- `gameoptions` is one text value with parts separated by `?`: `TimeLimit` (seconds),
  `GoalScore`, `MaxPlayers` (the player count the game reports when the match ends),
  `PugId` when one was given, and `mutator` with the class names of the active mutators.
- `replayid` is present when the server recorded a replay.
- `map_bounds` is present when the map has a navigation mesh. It is the box the minimap
  covers, for placing locations on a map picture.

### Map picture (optional)

After `insert_match` succeeds, and outside the sequence above, the server asks whether the
backend already has a picture of the map:

```
GET <base URL>/map_image_check/?map=<map name>
```

- Status 200 means "I have it" and ends the matter.
- Any other answer makes the server draw a top-down picture of the map from its navigation
  mesh and upload it: `POST <base URL>/map_image_upload/`, `multipart/form-data`, with the
  parts `map` (the map name), `map_bounds` (six numbers separated by commas: min X, Y, Z,
  then max X, Y, Z) and `image` (a 1024 x 1024 PNG named `<map name>.png`). A map without a
  navigation mesh has nothing to draw, so nothing is uploaded.

Both requests carry the `Authorization` header when a key is set. A failure here is logged
and never affects the match upload.

**If your backend has no use for map pictures, answer `/map_image_check/` with status 200.**
Otherwise the server draws and uploads a picture after every match.

## Log lines

All lines are in the server log under the category `LogStatSQL`.

| Line | Meaning |
|---|---|
| `Init - URL: ..., Enabled: ..., Key: SET, ..., SaveMatchJson: ..., SaveMatchDb: ...` | The settings in force for this match, after precedence. |
| `Mod.ini loaded - ...` | What was read from `Mod.ini`. |
| `URL '...' does not start with http:// or https://` | The base URL will probably not work. |
| `Match file saved: <path> (N players, N bytes)` | The match file was written. |
| `Match file NOT saved - ...` | Writing or renaming the file failed. |
| `Match file skipped - no player data` | No recorded player, so no file. |
| `Match saved to the game database (Saved/Mods.db): <match_id> (N players, N tables)` | The match's rows were written and committed. |
| `Match NOT saved to the game database - ...` | The rows were not written; nothing of that match is in the database. The line says which step failed. `could not start a transaction` means the database was locked for five seconds, or this is not a dedicated server. |
| `Match database write skipped - no player data` | No recorded player, so no rows. |
| `insert_match OK - MatchId: N` | The backend accepted the match and gave it this id. |
| `Match submission complete - MatchId: N` | The whole upload went through. |
| `insert_match failed - aborting submission` | The backend could not be reached or refused the match. Nothing was uploaded. |
| `POST <path> FAILED after 3 attempts (HTTP N)` | One request was given up on. `HTTP 0` means no answer. |
| `Submission skipped - no player data` | No recorded player, so no upload. |

## Building and testing

StatSQL is a UE 4.15 plugin for the UT4 source tree. Put this repository at
`UnrealTournament/Plugins/StatSQL` and build the dedicated server (`UE4Server`, Shipping) for
Win64 and for Linux the same way you build the rest of the tree. The binaries land in
`Binaries/Win64` and `Binaries/Linux`.

Keep one copy of the plugin under `Plugins`. A second copy anywhere below that folder makes
UnrealBuildTool fail with error CS0101 (duplicate module).

Module dependencies are `Core`, `CoreUObject`, `Engine`, `UnrealTournament`, `InputCore`,
`Http`, `Json` and `JsonUtilities`, all part of UT4 itself. To confirm a Windows build
depends on nothing else:

```
dumpbin /dependents UE4Server-StatSQL-Win64-Shipping.dll
```

The list should show only `UE4Server-*-Win64-Shipping.dll` modules from that set, plus
Windows and Visual C++ runtime libraries.

The plugin has automation tests for its JSON, settings and database code. In an editor
build, open Session Frontend, go to Automation and run the tests under `StatSQL`:
`StatSQL.Config.ModIniUrl`, `StatSQL.Serialization.MatchFile`,
`StatSQL.Serialization.FourTeams`, `StatSQL.Serialization.BlitzScore` and
`StatSQL.Database.MatchTables`. The database test checks the SQL the plugin produces; the
editor itself has no game database, so it does not write to one.

## License

Apache License 2.0. See `LICENSE`.
