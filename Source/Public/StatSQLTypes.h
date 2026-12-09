// StatSQLTypes.h
// Data structures for match stat collection and JSON serialization

#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Dom/JsonObject.h"

// Mod.ini helpers. Kept free of world/engine state so they can be unit tested.
namespace StatSQLConfig
{
	// Read a URL-valued key straight from ini text. FConfigFile cannot be trusted
	// with a URL: it reads lines with FParse::LineExtended(Exact=false), which
	// treats an unquoted "//" as the start of a comment, so Url=https://host
	// arrives as "https:". Accepts Url=https://host and Url="https://host"; in an
	// unquoted value anything after the first blank is a trailing comment.
	// Section and key match without case, the last matching line wins.
	// Returns false when the key is absent; an empty value still returns true.
	bool ReadIniUrl(const FString& IniText, const FString& Section, const FString& Key, FString& OutUrl);

	// Endpoint paths are appended as "/json_entry/" and so on, so the base URL
	// must not end in a slash.
	FString NormalizeBaseUrl(const FString& Url);
}

namespace StatSQLSnapshot
{
	// FlagRun finalizes Score after the WaitingPostMatch mutator callback.
	// Use the same lifetime kills + kill assists total even before highlights run.
	int32 PlayerScore(bool bIsFlagRun, float RecordedScore, int32 Kills, int32 KillAssists);
}

// Per-weapon kill/death tracking
struct FStatSQLWeaponData
{
	int32 Kills = 0;
	int32 Deaths = 0;
};

// Per-weapon accuracy tracking
struct FStatSQLAccuracyData
{
	float Shots = 0.f;
	float Hits = 0.f;
};

// Movement stats
struct FStatSQLMovementData
{
	float RunDist = 0.f;
	float InAirDist = 0.f;
	float TranslocDist = 0.f;
	float SlideDist = 0.f;
	float WallRunDist = 0.f;
	float NumDodges = 0.f;
	float NumWallDodges = 0.f;
	float NumJumps = 0.f;
	float NumFloorSlides = 0.f;
	float NumWallRuns = 0.f;
	float NumImpactJumps = 0.f;
	float NumLiftJumps = 0.f;
};

// Item pickup stats
struct FStatSQLItemData
{
	int32 ShieldBeltCount = 0;
	int32 ArmorVestCount = 0;
	int32 ArmorPadsCount = 0;
	int32 HelmetCount = 0;
	int32 UDamageCount = 0;
	int32 UDamageTime = 0;
	/** Siphon powerup pickups (Wipeout). SiphonPowerup reuses the stock Berserk
	 *  stat names to avoid an engine edit, so this reads NAME_BerserkCount. */
	int32 SiphonCount = 0;
	/** HP restored to teammates (Wipeout). Sourced from the GameMode's
	 *  HealingDoneThisMatch, not a PlayerState stat. */
	int32 HealingDone = 0;
};

// A single position sample along a flag carry route
struct FFlagRoutePoint
{
	float MatchSeconds = 0.f;
	FString Location;           // "X,Y,Z"
};

// Individual flag carry instance
struct FFlagCarryInstance
{
	float GrabTime = 0.f;       // Match seconds when grabbed
	float DropOrCapTime = 0.f;  // Match seconds when dropped/capped/returned
	float Duration = 0.f;       // How long held
	uint8 Period = 0;           // Period when grabbed
	FString Result;             // "capped", "returned", "dropped", "killed"
	FString CarrierID;          // StatsID of the carrier
	FString CarrierName;
	FString Team;               // Team of the carrier

	// Route tracking — sampled positions while carrying
	TArray<FFlagRoutePoint> Route;
};

// Per-player flag stats
struct FStatSQLFlagData
{
	int32 FlagCaptures = 0;
	int32 FlagReturns = 0;
	int32 FlagAssists = 0;
	int32 FlagGrabs = 0;
	int32 FlagHeldDeny = 0;
	int32 FlagHeldDenyTime = 0;
	int32 FlagReturnPoints = 0;
	int32 CarryAssists = 0;
	int32 CarryAssistPoints = 0;
	int32 FlagCapPoints = 0;
	int32 DefendAssist = 0;
	int32 DefendAssistPoints = 0;
	int32 ReturnAssist = 0;
	int32 ReturnAssistPoints = 0;
	int32 EnemyFCDamage = 0;
	int32 FCKills = 0;
	int32 FCKillPoints = 0;
	int32 FlagSupportKills = 0;
	int32 RegularKillPoints = 0;
	int32 AttackerScore = 0;
	int32 DefenderScore = 0;

	// Per-grab carry tracking
	TArray<FFlagCarryInstance> CarryInstances;
};

// Timeline event (kills, flag events, overtime, etc.)
struct FTimelineEvent
{
	float MatchSeconds = 0.f;
	float RealTimeSeconds = 0.f; // World seconds (absolute)
	uint8 Period = 0;          // 0=first half/regulation, 1=second half, 2+=overtime
	FString EventType;         // "kill", "suicide", "flag_cap", "flag_return", "flag_grab", "flag_deny", "overtime", "ace", "dark_horse", "clutch"
	FString ActorID;           // StatsID of player who did it
	FString TargetID;          // StatsID of victim (kills) or empty
	FString Detail;            // Weapon name for kills, reason for flags

	// Extended kill data (populated only for kill/suicide events)
	FString KillerName;
	FString KilledName;
	float KillDistance = 0.f;
	FString KillerLocation;    // World location as "X,Y,Z"
	FString KilledLocation;
	FString KilledTeam;
	FString KillerTeam;
	int32 VictimDamageDone = 0;
	int32 VictimHealth = 0;
	FString KilledLastVolume;  // Map zone name
	FString KillerLastVolume;
	FString ConsoleDeathMessage;

	// Actor location for flag events (flag_cap, flag_return, flag_grab, flag_drop, flag_deny)
	FString ActorLocation;     // World location as "X,Y,Z"

	// Extended flag_carry data (populated only for flag_carry events)
	FString CarrierName;
	FString Team;
	FString Result;            // "capped", "dropped", "returned"
	TArray<FFlagRoutePoint> Route;
};

// Single damage event for the damage feed
struct FDamageLogEntry
{
	FString AttackerID;
	FString VictimID;
	FString DamageType;   // Short name: "SniperHeadshot", "ShockCombo", etc.
	int32 DamageAmount = 0;
};

// Aggregated per-player match data
struct FPlayerMatchData
{
	FString StatsID;
	FString PlayerName;
	int32 TeamIndex = -1;
	int32 Score = 0;
	int32 Kills = 0;
	int32 Deaths = 0;
	int32 DamageDone = 0;
	float Ping = 0.f;

	// Multi-kills: [0]=double, [1]=triple, [2]=mega, [3]=ultra
	int32 MultiKills[4] = { 0, 0, 0, 0 };

	// Kill sprees: [0]=killing spree, [1]=rampage, [2]=dominating, [3]=unstoppable, [4]=godlike
	int32 Sprees[5] = { 0, 0, 0, 0, 0 };

	// Special
	int32 AirRox = 0;
	int32 FlakShreds = 0;

	// Sub-stat categories
	TMap<FName, FStatSQLWeaponData> WeaponStats;
	TMap<FName, FStatSQLAccuracyData> AccuracyStats;
	FStatSQLMovementData MovementStats;
	FStatSQLItemData ItemStats;
	FStatSQLFlagData FlagStats;

	// State tracking
	bool bDisconnected = false;     // Left before match end (stats already snapshotted)
	bool bStatsSnapshotted = false; // True once we've pulled from StatsData
};

// ============================================================
// JSON builder functions
// ============================================================

namespace StatSQLJson
{
	// Unknown/no-team stays unlabelled instead of being misreported as Blue.
	FString TeamName(int32 TeamIndex);
	// Add all observed teams; absent final scores are JSON null, never guessed.
	void AddTeamScores(const TSharedRef<FJsonObject>& Json,
		const TMap<int32, int32>& Scores, const TMap<FString, FPlayerMatchData>& Players);
	// Build JSON for insert_match
	TSharedRef<FJsonObject> BuildInsertMatch(const FString& GameMode, const FString& MapName, const FString& ServerName);

	// Build JSON for update_match
	TSharedRef<FJsonObject> BuildUpdateMatch(const FString& MatchId, int32 RedKills, int32 BlueKills,
		int32 RedScore, int32 BlueScore, int32 RedDeaths, int32 BlueDeaths,
		float RedDamage, float BlueDamage, const FString& GameOptions, const FString& ReplayId);

	// Build JSON for insert_player
	TSharedRef<FJsonObject> BuildInsertPlayer(const FString& PlayerID, const FString& PlayerName);

	// Build JSON for insert_matchstats
	TSharedRef<FJsonObject> BuildInsertMatchStats(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for insert_item
	TSharedRef<FJsonObject> BuildInsertItem(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for insert_weapon
	TSharedRef<FJsonObject> BuildInsertWeapon(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for insert_accuracy
	TSharedRef<FJsonObject> BuildInsertAccuracy(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for insert_movement
	TSharedRef<FJsonObject> BuildInsertMovement(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for insert_flag_stats
	TSharedRef<FJsonObject> BuildInsertFlagStats(const FString& MatchId, const FPlayerMatchData& Data);

	// Build JSON for timeline events
	TSharedRef<FJsonObject> BuildTimeline(const FString& MatchId, const TArray<FTimelineEvent>& Timeline);

	// Build JSON for flag carry routes (all players' carry instances)
	TSharedRef<FJsonObject> BuildFlagRoutes(const FString& MatchId, const TMap<FString, FPlayerMatchData>& PlayerData);

	// Build JSON for kill feed (POST /kill_feed_utpugs/<matchid>/)
	TSharedRef<FJsonObject> BuildKillFeedJson(const TArray<FTimelineEvent>& Timeline);
	FString BuildKillFeed(const TArray<FTimelineEvent>& Timeline);

	// Build JSON for damage feed (POST /damage_feed_utpugs/<matchid>/)
	TSharedRef<FJsonObject> BuildDamageFeedJson(const TArray<FDamageLogEntry>& DamageLog);
	FString BuildDamageFeed(const TArray<FDamageLogEntry>& DamageLog);

	// Serialize FJsonObject to string
	FString Serialize(const TSharedRef<FJsonObject>& JsonObj);

	// ---- Rules shared by the HTTP chain and the match file ----
	// Both must skip and order requests the same way, so the conditions live here.

	// insert_flag_stats is only submitted for CTF/FlagRun game modes.
	bool IsFlagGameMode(const FString& GameMode);

	// The kill feed is only submitted when the timeline holds a kill or a suicide.
	bool HasKillEvents(const TArray<FTimelineEvent>& Timeline);

	// Append one flag_carry event per carry that has a usable route (2+ points),
	// so the timeline carries the routes the heatmap draws.
	void AppendFlagCarryEvents(TArray<FTimelineEvent>& Timeline, const TMap<FString, FPlayerMatchData>& Players);

	// ---- Match file (Saved/StatSQL/Matches/<match_id>.json) ----

	// "<yyyymmdd-HHMMSS>_<map>_<8 hex>": unique per match, safe as a file name and
	// inside a URL path. Used as the file name and as the matchid in the file.
	FString MakeLocalMatchId(const FDateTime& EndedUtc, const FString& MapName, const FGuid& Guid);

	// One document holding every request of the submission chain, in order, as
	// {"path": ..., "body": ...}. It mirrors PostInsertMatch..PostUpdateMatch: same
	// builders, same order, same skip rules. MatchId stands in for the id a backend
	// would have returned for insert_match. Timeline is the raw timeline (flag
	// carries are appended to a copy here); UpdateMatch is the finished
	// update_match body. Headers are not recorded, so the API key cannot leak.
	TSharedRef<FJsonObject> BuildMatchFile(const FString& MatchId, const FString& EndedUtc,
		const FString& GameMode, const FString& MapName, const FString& ServerName,
		const TMap<FString, FPlayerMatchData>& Players, const TArray<FTimelineEvent>& Timeline,
		const TArray<FDamageLogEntry>& DamageLog, const TSharedRef<FJsonObject>& UpdateMatch);

	// Serialize without whitespace (the match file; HTTP bodies keep Serialize)
	FString SerializeCondensed(const TSharedRef<FJsonObject>& JsonObj);
}

// ---- Game database (Saved/Mods.db, through UUTGameInstance::ExecDatabaseCommand) ----

// One table's rows for one finished match. Every value is a complete SQL literal;
// a row may be shorter than Columns, and an empty value means NULL.
struct FStatSQLDbTable
{
	FString Name;
	TArray<FString> Columns;
	TArray<TArray<FString>> Rows;
};

namespace StatSQLDb
{
	// Runs one SQL statement. When OutRows is given, every result row is added to it
	// as its column texts. Returns false if the statement failed.
	typedef TFunction<bool(const FString& Sql, TArray<TArray<FString>>* OutRows)> FExec;

	// A string as a SQL expression that is plain ASCII whatever the string holds:
	// CAST(X'<its UTF-8 bytes in hex>' AS TEXT). The game passes SQL through an ANSI
	// conversion and has no parameter binding. Written this way a player name is
	// stored intact and cannot end the literal early.
	FString TextLiteral(const FString& Text);

	// A JSON value as a SQL literal: numbers as the JSON writer prints them, true and
	// false as 1 and 0, null as NULL, strings through TextLiteral, arrays and objects
	// as their JSON text.
	FString ValueLiteral(const TSharedPtr<FJsonValue>& Value);

	// A JSON key as a column name: letters, digits and underscore are kept.
	FString ColumnName(const FString& Key);

	// The stat tables for one match, built from the request bodies the HTTP chain
	// sends, so a column is named after the body field it holds:
	// StatSQL_Match, StatSQL_Player, StatSQL_MatchStats, StatSQL_ItemStats,
	// StatSQL_WeaponStats, StatSQL_AccuracyStats, StatSQL_MovementStats and, in flag
	// modes, StatSQL_FlagStats. The kill feed, damage feed and timeline are left out
	// on purpose: the game never frees a statement it has run, so only small,
	// one-row-per-player data goes through it. UpdateMatch is the finished
	// update_match body.
	void BuildMatchTables(const FString& MatchId, const FString& EndedUtc,
		const FString& GameMode, const FString& MapName, const FString& ServerName,
		const TMap<FString, FPlayerMatchData>& Players, const TSharedRef<FJsonObject>& UpdateMatch,
		TArray<FStatSQLDbTable>& OutTables);

	FString CreateTableSql(const FStatSQLDbTable& Table);
	FString AddColumnSql(const FString& TableName, const FString& Column);
	// One INSERT for up to RowCount rows starting at FirstRow
	FString InsertSql(const FStatSQLDbTable& Table, int32 FirstRow, int32 RowCount);

	// Write the tables in one transaction: all of the match or none of it. A table is
	// created on first use and gains any column it lacks, so a database written by an
	// older build keeps working. KnownColumns remembers, per table, the columns this
	// process has seen in the database, so the check is skipped while a match brings
	// nothing new; it is only updated after a commit.
	// On failure the transaction is rolled back and OutError says which step failed.
	bool WriteTables(const TArray<FStatSQLDbTable>& Tables, const FExec& Exec,
		TMap<FString, TArray<FString>>& KnownColumns, FString& OutError);
}
