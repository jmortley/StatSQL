// StatSQLTypes.cpp
// JSON builder implementations for all API endpoints

#include "StatSQLTypes.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

int32 StatSQLSnapshot::PlayerScore(bool bIsFlagRun, float RecordedScore, int32 Kills, int32 KillAssists)
{
	return bIsFlagRun ? Kills + KillAssists : int32(RecordedScore);
}

bool StatSQLConfig::ReadIniUrl(const FString& IniText, const FString& Section, const FString& Key, FString& OutUrl)
{
	TArray<FString> Lines;
	IniText.ParseIntoArrayLines(Lines, true);

	bool bInSection = false;
	bool bFound = false;
	for (FString Line : Lines)
	{
		Line.Trim();
		Line.TrimTrailing();
		if (Line.IsEmpty() || Line[0] == TEXT(';'))
		{
			continue;
		}
		if (Line[0] == TEXT('[') && Line[Line.Len() - 1] == TEXT(']'))
		{
			bInSection = Line.Mid(1, Line.Len() - 2).Equals(Section, ESearchCase::IgnoreCase);
			continue;
		}

		int32 EqualsIndex = INDEX_NONE;
		if (!bInSection || !Line.FindChar(TEXT('='), EqualsIndex))
		{
			continue;
		}
		FString LineKey = Line.Left(EqualsIndex);
		LineKey.TrimTrailing();
		if (!LineKey.Equals(Key, ESearchCase::IgnoreCase))
		{
			continue;
		}

		FString Value = Line.Mid(EqualsIndex + 1);
		Value.Trim();
		if (Value.StartsWith(TEXT("\"")))
		{
			// Quoted: everything up to the closing quote
			Value = Value.Mid(1);
			int32 QuoteIndex = INDEX_NONE;
			if (Value.FindChar(TEXT('"'), QuoteIndex))
			{
				Value = Value.Left(QuoteIndex);
			}
		}
		else
		{
			// Unquoted: a URL holds no blanks, so the first one starts a trailing comment
			for (int32 Index = 0; Index < Value.Len(); ++Index)
			{
				if (FChar::IsWhitespace(Value[Index]))
				{
					Value = Value.Left(Index);
					break;
				}
			}
		}
		OutUrl = Value;
		bFound = true;
	}
	return bFound;
}

FString StatSQLConfig::NormalizeBaseUrl(const FString& Url)
{
	FString Result = Url;
	Result.Trim();
	Result.TrimTrailing();
	while (Result.EndsWith(TEXT("/")))
	{
		Result = Result.LeftChop(1);
	}
	return Result;
}

namespace StatSQLJson
{

FString TeamName(int32 TeamIndex)
{
	switch (TeamIndex)
	{
	case 0: return TEXT("Red");
	case 1: return TEXT("Blue");
	case 2: return TEXT("Green");
	case 3: return TEXT("Yellow");
	default: return TEXT("");
	}
}

void AddTeamScores(const TSharedRef<FJsonObject>& Json,
	const TMap<int32, int32>& Scores, const TMap<FString, FPlayerMatchData>& Players)
{
	TArray<int32> Indices;
	Scores.GetKeys(Indices);
	for (const auto& Pair : Players)
	{
		const int32 Index = Pair.Value.TeamIndex;
		if (Index >= 0 && Index < 255) Indices.AddUnique(Index);
	}
	Indices.Sort();
	TArray<TSharedPtr<FJsonValue>> Teams;
	for (int32 Index : Indices)
	{
		if (Index < 0 || Index >= 255) continue;
		TSharedRef<FJsonObject> Team = MakeShareable(new FJsonObject());
		Team->SetNumberField(TEXT("id"), Index);
		Team->SetStringField(TEXT("name"), TeamName(Index));
		const int32* Score = Scores.Find(Index);
		if (Score) Team->SetNumberField(TEXT("score"), *Score);
		else Team->SetField(TEXT("score"), MakeShareable(new FJsonValueNull()));
		int32 Kills = 0, Deaths = 0;
		double Damage = 0;
		for (const auto& Pair : Players)
		{
			const FPlayerMatchData& Player = Pair.Value;
			if (Player.TeamIndex != Index) continue;
			Kills += Player.Kills;
			Deaths += Player.Deaths;
			Damage += Player.DamageDone;
		}
		Team->SetNumberField(TEXT("kills"), Kills);
		Team->SetNumberField(TEXT("deaths"), Deaths);
		Team->SetNumberField(TEXT("damage"), Damage);
		Teams.Add(MakeShareable(new FJsonValueObject(Team)));
	}
	Json->SetArrayField(TEXT("team_scores"), Teams);
	// Keep the legacy fields for older receivers, including their nullable schema.
	const int32* Red = Scores.Find(0);
	const int32* Blue = Scores.Find(1);
	if (Red) Json->SetNumberField(TEXT("redscore"), *Red);
	else Json->SetField(TEXT("redscore"), MakeShareable(new FJsonValueNull()));
	if (Blue) Json->SetNumberField(TEXT("bluescore"), *Blue);
	else Json->SetField(TEXT("bluescore"), MakeShareable(new FJsonValueNull()));
}

FString Serialize(const TSharedRef<FJsonObject>& JsonObj)
{
	FString Output;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	FJsonSerializer::Serialize(JsonObj, Writer);
	return Output;
}

TSharedRef<FJsonObject> BuildInsertMatch(const FString& GameMode, const FString& MapName, const FString& ServerName)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_match"));
	Json->SetStringField(TEXT("gamemode"), GameMode);
	Json->SetStringField(TEXT("gamemap"), MapName);
	Json->SetStringField(TEXT("servername"), ServerName);
	return Json;
}

TSharedRef<FJsonObject> BuildUpdateMatch(const FString& MatchId, int32 RedKills, int32 BlueKills,
	int32 RedScore, int32 BlueScore, int32 RedDeaths, int32 BlueDeaths,
	float RedDamage, float BlueDamage, const FString& GameOptions, const FString& ReplayId)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("update_match"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetNumberField(TEXT("redkills"), RedKills);
	Json->SetNumberField(TEXT("bluekills"), BlueKills);
	Json->SetNumberField(TEXT("redscore"), RedScore);
	Json->SetNumberField(TEXT("bluescore"), BlueScore);
	Json->SetNumberField(TEXT("reddeaths"), RedDeaths);
	Json->SetNumberField(TEXT("bluedeaths"), BlueDeaths);
	Json->SetNumberField(TEXT("reddamage"), RedDamage);
	Json->SetNumberField(TEXT("bluedamage"), BlueDamage);
	if (!GameOptions.IsEmpty())
	{
		Json->SetStringField(TEXT("gameoptions"), GameOptions);
	}
	if (!ReplayId.IsEmpty())
	{
		Json->SetStringField(TEXT("replayid"), ReplayId);
	}
	return Json;
}

TSharedRef<FJsonObject> BuildInsertPlayer(const FString& PlayerID, const FString& PlayerName)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_player"));
	Json->SetStringField(TEXT("playerid"), PlayerID);
	Json->SetStringField(TEXT("playername"), PlayerName);
	return Json;
}

TSharedRef<FJsonObject> BuildInsertMatchStats(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_matchstats"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);
	Json->SetNumberField(TEXT("score"), Data.Score);
	Json->SetNumberField(TEXT("kills"), Data.Kills);
	Json->SetNumberField(TEXT("deaths"), Data.Deaths);
	Json->SetNumberField(TEXT("ping"), Data.Ping);
	Json->SetStringField(TEXT("team"), TeamName(Data.TeamIndex));
	Json->SetNumberField(TEXT("team_index"), Data.TeamIndex);
	Json->SetNumberField(TEXT("damage"), Data.DamageDone);
	Json->SetNumberField(TEXT("multi0"), Data.MultiKills[0]);
	Json->SetNumberField(TEXT("multi1"), Data.MultiKills[1]);
	Json->SetNumberField(TEXT("multi2"), Data.MultiKills[2]);
	Json->SetNumberField(TEXT("multi3"), Data.MultiKills[3]);
	// Blueprint sends multi4 but StatNames only has 0-3; send 0 for compat
	Json->SetNumberField(TEXT("multi4"), 0);
	Json->SetNumberField(TEXT("spree0"), Data.Sprees[0]);
	Json->SetNumberField(TEXT("spree1"), Data.Sprees[1]);
	Json->SetNumberField(TEXT("spree2"), Data.Sprees[2]);
	Json->SetNumberField(TEXT("spree3"), Data.Sprees[3]);
	Json->SetNumberField(TEXT("spree4"), Data.Sprees[4]);
	return Json;
}

TSharedRef<FJsonObject> BuildInsertItem(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_item"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);
	Json->SetNumberField(TEXT("vest"), Data.ItemStats.ArmorVestCount);
	Json->SetNumberField(TEXT("pads"), Data.ItemStats.ArmorPadsCount);
	Json->SetNumberField(TEXT("helmet"), Data.ItemStats.HelmetCount);
	Json->SetNumberField(TEXT("belt"), Data.ItemStats.ShieldBeltCount);
	Json->SetNumberField(TEXT("udmgcount"), Data.ItemStats.UDamageCount);
	Json->SetNumberField(TEXT("udmgtime"), Data.ItemStats.UDamageTime);
	// Additive fields — the Django side validates strictly, so these must be
	// accepted there (model + validator) before a build sending them goes live.
	Json->SetNumberField(TEXT("siphoncount"), Data.ItemStats.SiphonCount);
	Json->SetNumberField(TEXT("healingdone"), Data.ItemStats.HealingDone);
	return Json;
}

// Helper to get weapon stat value with fallback
static int32 GetWeaponStat(const TMap<FName, FStatSQLWeaponData>& Stats, FName Key, bool bKills)
{
	const FStatSQLWeaponData* Found = Stats.Find(Key);
	if (Found)
	{
		return bKills ? Found->Kills : Found->Deaths;
	}
	return 0;
}

TSharedRef<FJsonObject> BuildInsertWeapon(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_weapon"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);

	const auto& W = Data.WeaponStats;

	// Each weapon stat key stores both kills AND deaths in the FStatSQLWeaponData struct
	// true = get kills, false = get deaths

	// Headshots (sniper headshot)
	Json->SetNumberField(TEXT("HeadshotKills"), GetWeaponStat(W, FName(TEXT("SniperHeadshotKills")), true));
	Json->SetNumberField(TEXT("HeadshotDeaths"), GetWeaponStat(W, FName(TEXT("SniperHeadshotKills")), false));

	// Sniper
	Json->SetNumberField(TEXT("SniperKills"), GetWeaponStat(W, FName(TEXT("SniperKills")), true));
	Json->SetNumberField(TEXT("SniperDeaths"), GetWeaponStat(W, FName(TEXT("SniperKills")), false));

	// Shock combo
	Json->SetNumberField(TEXT("ComboKills"), GetWeaponStat(W, FName(TEXT("ShockComboKills")), true));
	Json->SetNumberField(TEXT("ComboDeaths"), GetWeaponStat(W, FName(TEXT("ShockComboKills")), false));

	// Shock core
	Json->SetNumberField(TEXT("CoreKills"), GetWeaponStat(W, FName(TEXT("ShockCoreKills")), true));
	Json->SetNumberField(TEXT("CoreDeaths"), GetWeaponStat(W, FName(TEXT("ShockCoreKills")), false));

	// Shock beam
	Json->SetNumberField(TEXT("BeamKills"), GetWeaponStat(W, FName(TEXT("ShockBeamKills")), true));
	Json->SetNumberField(TEXT("BeamDeaths"), GetWeaponStat(W, FName(TEXT("ShockBeamKills")), false));

	// Hammer
	Json->SetNumberField(TEXT("HammerKills"), GetWeaponStat(W, FName(TEXT("ImpactHammerKills")), true));
	Json->SetNumberField(TEXT("HammerDeaths"), GetWeaponStat(W, FName(TEXT("ImpactHammerKills")), false));

	// Enforcer
	Json->SetNumberField(TEXT("EnforcerKills"), GetWeaponStat(W, FName(TEXT("EnforcerKills")), true));
	Json->SetNumberField(TEXT("EnforcerDeaths"), GetWeaponStat(W, FName(TEXT("EnforcerKills")), false));

	// Bio
	Json->SetNumberField(TEXT("BioKills"), GetWeaponStat(W, FName(TEXT("BioRifleKills")), true));
	Json->SetNumberField(TEXT("BioDeaths"), GetWeaponStat(W, FName(TEXT("BioRifleKills")), false));

	// Link primary
	Json->SetNumberField(TEXT("LinkKills"), GetWeaponStat(W, FName(TEXT("LinkKills")), true));
	Json->SetNumberField(TEXT("LinkDeaths"), GetWeaponStat(W, FName(TEXT("LinkKills")), false));

	// Link beam
	Json->SetNumberField(TEXT("LinkBeamKills"), GetWeaponStat(W, FName(TEXT("LinkBeamKills")), true));
	Json->SetNumberField(TEXT("LinkBeamDeaths"), GetWeaponStat(W, FName(TEXT("LinkBeamKills")), false));

	// Minigun primary
	Json->SetNumberField(TEXT("MinigunKills"), GetWeaponStat(W, FName(TEXT("MinigunKills")), true));
	Json->SetNumberField(TEXT("MinigunDeaths"), GetWeaponStat(W, FName(TEXT("MinigunKills")), false));

	// Minigun shard
	Json->SetNumberField(TEXT("MinigunShardKills"), GetWeaponStat(W, FName(TEXT("MinigunShardKills")), true));
	Json->SetNumberField(TEXT("MinigunShardDeaths"), GetWeaponStat(W, FName(TEXT("MinigunShardKills")), false));

	// Flak shard
	Json->SetNumberField(TEXT("FlakShardKills"), GetWeaponStat(W, FName(TEXT("FlakShardKills")), true));
	Json->SetNumberField(TEXT("FlakShardDeaths"), GetWeaponStat(W, FName(TEXT("FlakShardKills")), false));

	// Flak shell
	Json->SetNumberField(TEXT("FlakShellKills"), GetWeaponStat(W, FName(TEXT("FlakShellKills")), true));
	Json->SetNumberField(TEXT("FlakShellDeaths"), GetWeaponStat(W, FName(TEXT("FlakShellKills")), false));

	// Flak shreds (special)
	Json->SetNumberField(TEXT("FlakShreds"), Data.FlakShreds);

	// Rocket
	Json->SetNumberField(TEXT("RocketKills"), GetWeaponStat(W, FName(TEXT("RocketKills")), true));
	Json->SetNumberField(TEXT("RocketDeaths"), GetWeaponStat(W, FName(TEXT("RocketKills")), false));

	// Air rox (special)
	Json->SetNumberField(TEXT("AirRox"), Data.AirRox);

	// Lightning rifle secondary
	Json->SetNumberField(TEXT("LightningSKills"), GetWeaponStat(W, FName(TEXT("LightningRifleSecondaryKills")), true));
	Json->SetNumberField(TEXT("LightningSDeaths"), GetWeaponStat(W, FName(TEXT("LightningRifleSecondaryKills")), false));

	// Lightning rifle primary
	Json->SetNumberField(TEXT("LightningPKills"), GetWeaponStat(W, FName(TEXT("LightningRiflePrimaryKills")), true));
	Json->SetNumberField(TEXT("LightningPDeaths"), GetWeaponStat(W, FName(TEXT("LightningRiflePrimaryKills")), false));

	// Lightning rifle headshot (tertiary)
	Json->SetNumberField(TEXT("LightningRifleHeadshotKills"), GetWeaponStat(W, FName(TEXT("LightningRifleTertiaryKills")), true));
	Json->SetNumberField(TEXT("LightningRifleHeadshotDeaths"), GetWeaponStat(W, FName(TEXT("LightningRifleTertiaryKills")), false));

	// Redeemer
	Json->SetNumberField(TEXT("RedeemerKills"), GetWeaponStat(W, FName(TEXT("RedeemerKills")), true));
	Json->SetNumberField(TEXT("RedeemerDeaths"), GetWeaponStat(W, FName(TEXT("RedeemerKills")), false));

	// Telefrag
	Json->SetNumberField(TEXT("TelefragKills"), GetWeaponStat(W, FName(TEXT("TelefragKills")), true));
	Json->SetNumberField(TEXT("TeleFragDeaths"), GetWeaponStat(W, FName(TEXT("TelefragKills")), false));

	return Json;
}

// Helper to get accuracy stat value
static float GetAccuracyStat(const TMap<FName, FStatSQLAccuracyData>& Stats, FName Key, bool bShots)
{
	const FStatSQLAccuracyData* Found = Stats.Find(Key);
	if (Found)
	{
		return bShots ? Found->Shots : Found->Hits;
	}
	return 0.f;
}

TSharedRef<FJsonObject> BuildInsertAccuracy(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_accuracy"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);

	const auto& A = Data.AccuracyStats;

	// Key is always the "Shots" FName — both Shots and Hits live in the same struct
	Json->SetNumberField(TEXT("SniperShots"), GetAccuracyStat(A, FName(TEXT("SniperShots")), true));
	Json->SetNumberField(TEXT("SniperHits"), GetAccuracyStat(A, FName(TEXT("SniperShots")), false));
	Json->SetNumberField(TEXT("ShockShots"), GetAccuracyStat(A, FName(TEXT("ShockRifleShots")), true));
	Json->SetNumberField(TEXT("ShockHits"), GetAccuracyStat(A, FName(TEXT("ShockRifleShots")), false));
	Json->SetNumberField(TEXT("InstagibShots"), GetAccuracyStat(A, FName(TEXT("InstagibShots")), true));
	Json->SetNumberField(TEXT("InstagibHits"), GetAccuracyStat(A, FName(TEXT("InstagibShots")), false));
	Json->SetNumberField(TEXT("EnforcerShots"), GetAccuracyStat(A, FName(TEXT("EnforcerShots")), true));
	Json->SetNumberField(TEXT("EnforcerHits"), GetAccuracyStat(A, FName(TEXT("EnforcerShots")), false));
	Json->SetNumberField(TEXT("BioRifleShots"), GetAccuracyStat(A, FName(TEXT("BioRifleShots")), true));
	Json->SetNumberField(TEXT("BioRifleHits"), GetAccuracyStat(A, FName(TEXT("BioRifleShots")), false));
	Json->SetNumberField(TEXT("LinkShots"), GetAccuracyStat(A, FName(TEXT("LinkShots")), true));
	Json->SetNumberField(TEXT("LinkHits"), GetAccuracyStat(A, FName(TEXT("LinkShots")), false));
	Json->SetNumberField(TEXT("MinigunShots"), GetAccuracyStat(A, FName(TEXT("MinigunShots")), true));
	Json->SetNumberField(TEXT("MinigunHits"), GetAccuracyStat(A, FName(TEXT("MinigunShots")), false));
	Json->SetNumberField(TEXT("FlakShots"), GetAccuracyStat(A, FName(TEXT("FlakShots")), true));
	Json->SetNumberField(TEXT("FlakHits"), GetAccuracyStat(A, FName(TEXT("FlakShots")), false));
	Json->SetNumberField(TEXT("RocketShots"), GetAccuracyStat(A, FName(TEXT("RocketShots")), true));
	Json->SetNumberField(TEXT("RocketHits"), GetAccuracyStat(A, FName(TEXT("RocketShots")), false));
	Json->SetNumberField(TEXT("LightningRifleShots"), GetAccuracyStat(A, FName(TEXT("LightningRifleShots")), true));
	Json->SetNumberField(TEXT("LightningRifleHits"), GetAccuracyStat(A, FName(TEXT("LightningRifleShots")), false));

	return Json;
}

TSharedRef<FJsonObject> BuildInsertMovement(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_movement"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);

	const auto& M = Data.MovementStats;

	Json->SetNumberField(TEXT("RunDist"), M.RunDist);
	Json->SetNumberField(TEXT("InAirDist"), M.InAirDist);
	Json->SetNumberField(TEXT("TranslocDist"), M.TranslocDist);
	Json->SetNumberField(TEXT("NumDodges"), M.NumDodges);
	Json->SetNumberField(TEXT("NumWallDodges"), M.NumWallDodges);
	Json->SetNumberField(TEXT("NumJumps"), M.NumJumps);
	Json->SetNumberField(TEXT("NumFloorSlides"), M.NumFloorSlides);
	Json->SetNumberField(TEXT("NumWallRuns"), M.NumWallRuns);
	Json->SetNumberField(TEXT("SlideDist"), M.SlideDist);
	Json->SetNumberField(TEXT("NumImpactJumps"), M.NumImpactJumps);
	Json->SetNumberField(TEXT("WallRunDist"), M.WallRunDist);

	return Json;
}

TSharedRef<FJsonObject> BuildInsertFlagStats(const FString& MatchId, const FPlayerMatchData& Data)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_flag_stats"));
	Json->SetStringField(TEXT("matchid"), MatchId);
	Json->SetStringField(TEXT("playerid"), Data.StatsID);

	const auto& F = Data.FlagStats;

	Json->SetNumberField(TEXT("FlagCaps"), F.FlagCaptures);
	Json->SetNumberField(TEXT("FlagReturns"), F.FlagReturns);
	Json->SetNumberField(TEXT("FlagAssists"), F.FlagAssists);
	Json->SetNumberField(TEXT("FlagHeldDeny"), F.FlagHeldDeny);
	Json->SetNumberField(TEXT("FlagHeldDenyTime"), F.FlagHeldDenyTime);
	Json->SetNumberField(TEXT("FlagReturnPoints"), F.FlagReturnPoints);
	Json->SetNumberField(TEXT("CarryAssists"), F.CarryAssists);
	Json->SetNumberField(TEXT("CarryAssistPoints"), F.CarryAssistPoints);
	Json->SetNumberField(TEXT("FlagCapPoints"), F.FlagCapPoints);
	Json->SetNumberField(TEXT("DefendAssist"), F.DefendAssist);
	Json->SetNumberField(TEXT("DefendAssistPoints"), F.DefendAssistPoints);
	Json->SetNumberField(TEXT("ReturnAssist"), F.ReturnAssist);
	Json->SetNumberField(TEXT("ReturnAssistPoints"), F.ReturnAssistPoints);
	Json->SetNumberField(TEXT("EnemyFCDamage"), F.EnemyFCDamage);
	Json->SetNumberField(TEXT("FCKills"), F.FCKills);
	Json->SetNumberField(TEXT("FCKillsPoints"), F.FCKillPoints);
	Json->SetNumberField(TEXT("FlagSupportKills"), F.FlagSupportKills);
	Json->SetNumberField(TEXT("RegularKillPoints"), F.RegularKillPoints);
	Json->SetNumberField(TEXT("FlagGrabs"), F.FlagGrabs);
	Json->SetNumberField(TEXT("AttackerScore"), F.AttackerScore);
	Json->SetNumberField(TEXT("DefenderScore"), F.DefenderScore);

	return Json;
}

TSharedRef<FJsonObject> BuildTimeline(const FString& MatchId, const TArray<FTimelineEvent>& Timeline)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_timeline"));
	Json->SetStringField(TEXT("matchid"), MatchId);

	TArray<TSharedPtr<FJsonValue>> EventsArray;
	for (const auto& Event : Timeline)
	{
		TSharedRef<FJsonObject> EventObj = MakeShareable(new FJsonObject());
		EventObj->SetNumberField(TEXT("match_seconds"), Event.MatchSeconds);
		EventObj->SetNumberField(TEXT("real_time_seconds"), Event.RealTimeSeconds);
		EventObj->SetNumberField(TEXT("period"), Event.Period);
		EventObj->SetStringField(TEXT("event_type"), Event.EventType);

		if (!Event.ActorID.IsEmpty()) EventObj->SetStringField(TEXT("actor_id"), Event.ActorID);
		if (!Event.TargetID.IsEmpty()) EventObj->SetStringField(TEXT("target_id"), Event.TargetID);
		if (!Event.Detail.IsEmpty()) EventObj->SetStringField(TEXT("detail"), Event.Detail);
		if (!Event.ActorLocation.IsEmpty()) EventObj->SetStringField(TEXT("actor_location"), Event.ActorLocation);

		// Extended kill data (only present for kill/suicide events)
		if (Event.EventType == TEXT("kill") || Event.EventType == TEXT("suicide"))
		{
			if (!Event.KillerName.IsEmpty()) EventObj->SetStringField(TEXT("killer_name"), Event.KillerName);
			if (!Event.KilledName.IsEmpty()) EventObj->SetStringField(TEXT("killed_name"), Event.KilledName);
			EventObj->SetNumberField(TEXT("kill_distance"), Event.KillDistance);
			if (!Event.KillerLocation.IsEmpty()) EventObj->SetStringField(TEXT("killer_location"), Event.KillerLocation);
			if (!Event.KilledLocation.IsEmpty()) EventObj->SetStringField(TEXT("killed_location"), Event.KilledLocation);
			if (!Event.KilledTeam.IsEmpty()) EventObj->SetStringField(TEXT("killed_team"), Event.KilledTeam);
			if (!Event.KillerTeam.IsEmpty()) EventObj->SetStringField(TEXT("killer_team"), Event.KillerTeam);
			EventObj->SetNumberField(TEXT("victim_damage_done"), Event.VictimDamageDone);
			EventObj->SetNumberField(TEXT("victim_health"), Event.VictimHealth);
			if (!Event.KilledLastVolume.IsEmpty()) EventObj->SetStringField(TEXT("killed_last_volume"), Event.KilledLastVolume);
			if (!Event.KillerLastVolume.IsEmpty()) EventObj->SetStringField(TEXT("killer_last_volume"), Event.KillerLastVolume);
			if (!Event.ConsoleDeathMessage.IsEmpty()) EventObj->SetStringField(TEXT("console_death_message"), Event.ConsoleDeathMessage);
		}

		// Flag carry route data
		if (Event.EventType == TEXT("flag_carry") && Event.Route.Num() > 0)
		{
			if (!Event.CarrierName.IsEmpty()) EventObj->SetStringField(TEXT("carrier_name"), Event.CarrierName);
			if (!Event.Team.IsEmpty()) EventObj->SetStringField(TEXT("team"), Event.Team);
			if (!Event.Result.IsEmpty()) EventObj->SetStringField(TEXT("result"), Event.Result);

			TArray<TSharedPtr<FJsonValue>> RouteArray;
			for (const FFlagRoutePoint& Pt : Event.Route)
			{
				TSharedRef<FJsonObject> PtObj = MakeShareable(new FJsonObject());
				PtObj->SetNumberField(TEXT("t"), Pt.MatchSeconds);
				PtObj->SetStringField(TEXT("pos"), Pt.Location);
				RouteArray.Add(MakeShareable(new FJsonValueObject(PtObj)));
			}
			EventObj->SetArrayField(TEXT("route"), RouteArray);
		}

		EventsArray.Add(MakeShareable(new FJsonValueObject(EventObj)));
	}
	Json->SetArrayField(TEXT("events"), EventsArray);

	return Json;
}

TSharedRef<FJsonObject> BuildFlagRoutes(const FString& MatchId, const TMap<FString, FPlayerMatchData>& PlayerData)
{
	TSharedRef<FJsonObject> Json = MakeShareable(new FJsonObject());
	Json->SetStringField(TEXT("request"), TEXT("insert_flag_routes"));
	Json->SetStringField(TEXT("matchid"), MatchId);

	TArray<TSharedPtr<FJsonValue>> RoutesArray;
	for (const auto& Pair : PlayerData)
	{
		const FPlayerMatchData& Data = Pair.Value;
		for (const FFlagCarryInstance& Carry : Data.FlagStats.CarryInstances)
		{
			if (Carry.Route.Num() < 2) continue; // Need at least grab + end point

			TSharedRef<FJsonObject> RouteObj = MakeShareable(new FJsonObject());
			RouteObj->SetStringField(TEXT("carrier_id"), Carry.CarrierID);
			RouteObj->SetStringField(TEXT("carrier_name"), Carry.CarrierName);
			RouteObj->SetStringField(TEXT("team"), Carry.Team);
			RouteObj->SetNumberField(TEXT("grab_time"), Carry.GrabTime);
			RouteObj->SetNumberField(TEXT("end_time"), Carry.DropOrCapTime);
			RouteObj->SetNumberField(TEXT("duration"), Carry.Duration);
			RouteObj->SetNumberField(TEXT("period"), Carry.Period);
			RouteObj->SetStringField(TEXT("result"), Carry.Result);

			TArray<TSharedPtr<FJsonValue>> PointsArray;
			for (const FFlagRoutePoint& Pt : Carry.Route)
			{
				TSharedRef<FJsonObject> PtObj = MakeShareable(new FJsonObject());
				PtObj->SetNumberField(TEXT("t"), Pt.MatchSeconds);
				PtObj->SetStringField(TEXT("pos"), Pt.Location);
				PointsArray.Add(MakeShareable(new FJsonValueObject(PtObj)));
			}
			RouteObj->SetArrayField(TEXT("route"), PointsArray);

			RoutesArray.Add(MakeShareable(new FJsonValueObject(RouteObj)));
		}
	}
	Json->SetArrayField(TEXT("carries"), RoutesArray);

	return Json;
}

TSharedRef<FJsonObject> BuildKillFeedJson(const TArray<FTimelineEvent>& Timeline)
{
	TSharedRef<FJsonObject> Root = MakeShareable(new FJsonObject());
	TArray<TSharedPtr<FJsonValue>> KillArray;

	for (const FTimelineEvent& Event : Timeline)
	{
		if (Event.EventType != TEXT("kill") && Event.EventType != TEXT("suicide")) continue;

		TSharedRef<FJsonObject> Kill = MakeShareable(new FJsonObject());
		Kill->SetStringField(TEXT("killer_id"), Event.ActorID);
		Kill->SetStringField(TEXT("killed_id"), Event.TargetID);
		Kill->SetStringField(TEXT("damage_type"), Event.Detail);
		Kill->SetNumberField(TEXT("time_stamp"), Event.MatchSeconds);
		Kill->SetStringField(TEXT("killer_name"), Event.KillerName);
		Kill->SetStringField(TEXT("killed_name"), Event.KilledName);
		Kill->SetNumberField(TEXT("kill_distance"), Event.KillDistance);
		Kill->SetStringField(TEXT("killer_team"), Event.KillerTeam);
		Kill->SetStringField(TEXT("killed_team"), Event.KilledTeam);

		KillArray.Add(MakeShareable(new FJsonValueObject(Kill)));
	}

	Root->SetArrayField(TEXT("kill_feed_utpugs"), KillArray);
	return Root;
}

FString BuildKillFeed(const TArray<FTimelineEvent>& Timeline)
{
	return Serialize(BuildKillFeedJson(Timeline));
}

TSharedRef<FJsonObject> BuildDamageFeedJson(const TArray<FDamageLogEntry>& DamageLog)
{
	TSharedRef<FJsonObject> Root = MakeShareable(new FJsonObject());
	TArray<TSharedPtr<FJsonValue>> DamageArray;

	for (const FDamageLogEntry& Entry : DamageLog)
	{
		TSharedRef<FJsonObject> Dmg = MakeShareable(new FJsonObject());
		Dmg->SetStringField(TEXT("attacker_id"), Entry.AttackerID);
		Dmg->SetStringField(TEXT("victim_id"), Entry.VictimID);
		Dmg->SetStringField(TEXT("damage_type"), Entry.DamageType);
		Dmg->SetNumberField(TEXT("damage_amount"), Entry.DamageAmount);

		DamageArray.Add(MakeShareable(new FJsonValueObject(Dmg)));
	}

	Root->SetArrayField(TEXT("damage_feed_utpugs"), DamageArray);
	return Root;
}

FString BuildDamageFeed(const TArray<FDamageLogEntry>& DamageLog)
{
	return Serialize(BuildDamageFeedJson(DamageLog));
}

bool IsFlagGameMode(const FString& GameMode)
{
	return GameMode.Contains(TEXT("CTF")) || GameMode.Contains(TEXT("FlagRun"));
}

bool HasKillEvents(const TArray<FTimelineEvent>& Timeline)
{
	for (const FTimelineEvent& Event : Timeline)
	{
		if (Event.EventType == TEXT("kill") || Event.EventType == TEXT("suicide"))
		{
			return true;
		}
	}
	return false;
}

void AppendFlagCarryEvents(TArray<FTimelineEvent>& Timeline, const TMap<FString, FPlayerMatchData>& Players)
{
	for (const auto& Pair : Players)
	{
		const FPlayerMatchData& Data = Pair.Value;
		for (const FFlagCarryInstance& Carry : Data.FlagStats.CarryInstances)
		{
			if (Carry.Route.Num() < 2) continue;

			FTimelineEvent CarryEvent;
			CarryEvent.EventType = TEXT("flag_carry");
			CarryEvent.MatchSeconds = Carry.GrabTime;
			CarryEvent.Period = Carry.Period;
			CarryEvent.ActorID = Carry.CarrierID;
			CarryEvent.Detail = Carry.Result;

			// Store route, team, and carrier name as extra fields
			CarryEvent.CarrierName = Carry.CarrierName;
			CarryEvent.Team = Carry.Team;
			CarryEvent.Result = Carry.Result;
			CarryEvent.Route = Carry.Route;

			Timeline.Add(CarryEvent);
		}
	}
}

FString MakeLocalMatchId(const FDateTime& EndedUtc, const FString& MapName, const FGuid& Guid)
{
	// Keep only characters that are safe in a file name and in a URL path
	FString SafeMap;
	for (int32 Index = 0; Index < MapName.Len() && SafeMap.Len() < 48; ++Index)
	{
		const TCHAR Char = MapName[Index];
		const bool bSafe = (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('A') && Char <= TEXT('Z'))
			|| (Char >= TEXT('0') && Char <= TEXT('9')) || Char == TEXT('-') || Char == TEXT('_');
		SafeMap.AppendChar(bSafe ? Char : TEXT('_'));
	}
	if (SafeMap.IsEmpty())
	{
		SafeMap = TEXT("map");
	}

	return FString::Printf(TEXT("%s_%s_%s"), *EndedUtc.ToString(TEXT("%Y%m%d-%H%M%S")), *SafeMap,
		*Guid.ToString(EGuidFormats::Digits).Left(8).ToLower());
}

// One {"path", "body"} entry of the match file's request list
static void AddMatchFileRequest(TArray<TSharedPtr<FJsonValue>>& Requests, const FString& Path, const TSharedRef<FJsonObject>& Body)
{
	TSharedRef<FJsonObject> Request = MakeShareable(new FJsonObject());
	Request->SetStringField(TEXT("path"), Path);
	Request->SetObjectField(TEXT("body"), Body);
	Requests.Add(MakeShareable(new FJsonValueObject(Request)));
}

TSharedRef<FJsonObject> BuildMatchFile(const FString& MatchId, const FString& EndedUtc,
	const FString& GameMode, const FString& MapName, const FString& ServerName,
	const TMap<FString, FPlayerMatchData>& Players, const TArray<FTimelineEvent>& Timeline,
	const TArray<FDamageLogEntry>& DamageLog, const TSharedRef<FJsonObject>& UpdateMatch)
{
	// KEEP IN STEP with the HTTP chain in MutStatSQL.cpp (PostInsertMatch ..
	// PostUpdateMatch): one entry per request it would send, same order.
	TArray<TSharedPtr<FJsonValue>> Requests;

	AddMatchFileRequest(Requests, TEXT("/json_entry/"), BuildInsertMatch(GameMode, MapName, ServerName));

	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/json_entry/"), BuildInsertPlayer(Pair.Value.StatsID, Pair.Value.PlayerName));
	}
	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/json_entry/"), BuildInsertMatchStats(MatchId, Pair.Value));
	}
	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/json_entry/"), BuildInsertItem(MatchId, Pair.Value));
	}
	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/weapon_entry/"), BuildInsertWeapon(MatchId, Pair.Value));
	}
	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/weapon_entry/"), BuildInsertAccuracy(MatchId, Pair.Value));
	}
	for (const auto& Pair : Players)
	{
		AddMatchFileRequest(Requests, TEXT("/movement_entry/"), BuildInsertMovement(MatchId, Pair.Value));
	}
	if (IsFlagGameMode(GameMode))
	{
		for (const auto& Pair : Players)
		{
			AddMatchFileRequest(Requests, TEXT("/flag_entry/"), BuildInsertFlagStats(MatchId, Pair.Value));
		}
	}
	if (HasKillEvents(Timeline))
	{
		AddMatchFileRequest(Requests, FString::Printf(TEXT("/kill_feed_utpugs/%s/"), *MatchId), BuildKillFeedJson(Timeline));
	}
	if (DamageLog.Num() > 0)
	{
		AddMatchFileRequest(Requests, FString::Printf(TEXT("/damage_feed_utpugs/%s/"), *MatchId), BuildDamageFeedJson(DamageLog));
	}

	// The chain appends the flag carries just before it posts the timeline; do the
	// same on a copy so the caller's timeline is left for the chain to extend.
	TArray<FTimelineEvent> Events = Timeline;
	AppendFlagCarryEvents(Events, Players);
	if (Events.Num() > 0)
	{
		AddMatchFileRequest(Requests, FString::Printf(TEXT("/timeline_entry/%s/"), *MatchId), BuildTimeline(MatchId, Events));
	}

	AddMatchFileRequest(Requests, TEXT("/json_entry/"), UpdateMatch);

	TSharedRef<FJsonObject> File = MakeShareable(new FJsonObject());
	File->SetStringField(TEXT("format"), TEXT("statsql-match"));
	File->SetNumberField(TEXT("version"), 1);
	File->SetStringField(TEXT("match_id"), MatchId);
	File->SetStringField(TEXT("ended_utc"), EndedUtc);
	File->SetStringField(TEXT("gamemode"), GameMode);
	File->SetStringField(TEXT("gamemap"), MapName);
	File->SetStringField(TEXT("servername"), ServerName);
	File->SetNumberField(TEXT("player_count"), Players.Num());
	File->SetArrayField(TEXT("requests"), Requests);
	return File;
}

FString SerializeCondensed(const TSharedRef<FJsonObject>& JsonObj)
{
	FString Output;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
	FJsonSerializer::Serialize(JsonObj, Writer);
	return Output;
}

} // namespace StatSQLJson

namespace StatSQLDb
{

// Rows per INSERT. A match has one row per player in each table, so this is
// normally one statement per table.
static const int32 RowsPerInsert = 50;

FString TextLiteral(const FString& Text)
{
	if (Text.IsEmpty())
	{
		return TEXT("''");
	}

	const FTCHARToUTF8 Utf8(*Text);
	const TCHAR* Digits = TEXT("0123456789abcdef");
	FString Out;
	Out.Reserve(Utf8.Length() * 2 + 18);
	Out += TEXT("CAST(X'");
	for (int32 Index = 0; Index < Utf8.Length(); ++Index)
	{
		const uint8 Byte = (uint8)Utf8.Get()[Index];
		Out.AppendChar(Digits[Byte >> 4]);
		Out.AppendChar(Digits[Byte & 15]);
	}
	Out += TEXT("' AS TEXT)");
	return Out;
}

// A bit test, because the build uses fast floating point and may drop a NaN self-comparison
static bool IsFiniteNumber(double Number)
{
	uint64 Bits = 0;
	FMemory::Memcpy(&Bits, &Number, sizeof(Bits));
	return (Bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
}

FString ValueLiteral(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value.IsValid())
	{
		return TEXT("NULL");
	}

	switch (Value->Type)
	{
	case EJson::String:
		return TextLiteral(Value->AsString());

	case EJson::Number:
	{
		// Same text as the JSON writer gives a number; NaN and infinity are not SQL
		const double Number = Value->AsNumber();
		return IsFiniteNumber(Number) ? FString::Printf(TEXT("%.17g"), Number) : FString(TEXT("NULL"));
	}

	case EJson::Boolean:
		return FString(Value->AsBool() ? TEXT("1") : TEXT("0"));

	case EJson::Array:
	{
		FString Text;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Value->AsArray(), Writer);
		return TextLiteral(Text);
	}

	case EJson::Object:
	{
		const TSharedPtr<FJsonObject> Object = Value->AsObject();
		return Object.IsValid() ? TextLiteral(StatSQLJson::SerializeCondensed(Object.ToSharedRef())) : FString(TEXT("NULL"));
	}

	default:
		return TEXT("NULL");
	}
}

FString ColumnName(const FString& Key)
{
	FString Out;
	for (int32 Index = 0; Index < Key.Len(); ++Index)
	{
		const TCHAR Char = Key[Index];
		const bool bSafe = (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('A') && Char <= TEXT('Z'))
			|| (Char >= TEXT('0') && Char <= TEXT('9')) || Char == TEXT('_');
		Out.AppendChar(bSafe ? Char : TEXT('_'));
	}
	if (Out.IsEmpty() || (Out[0] >= TEXT('0') && Out[0] <= TEXT('9')))
	{
		Out = TEXT("c_") + Out;
	}
	return Out;
}

// Put a value into a row, adding the column to the table if it is new. An empty
// slot means "not set", which InsertSql writes as NULL.
static void SetColumn(FStatSQLDbTable& Table, TArray<FString>& Row, const FString& Column, const FString& Literal)
{
	FString Name = Column;
	for (int32 Suffix = 2; ; ++Suffix)
	{
		// SQLite compares column names without regard to case, and so does FString
		int32 Index = Table.Columns.IndexOfByKey(Name);
		if (Index == INDEX_NONE)
		{
			Index = Table.Columns.Add(Name);
		}
		if (Row.Num() <= Index)
		{
			Row.SetNum(Index + 1);
		}
		if (Row[Index].IsEmpty())
		{
			Row[Index] = Literal;
			return;
		}
		// Two fields of one body whose names differ only by case: keep both
		Name = FString::Printf(TEXT("%s_%d"), *Column, Suffix);
	}
}

// One column per field of a request body. "request" only names the request kind
// and "matchid" is replaced by the table's own match_id column.
static void AddBodyColumns(FStatSQLDbTable& Table, TArray<FString>& Row, const TSharedRef<FJsonObject>& Body)
{
	for (const auto& Pair : Body->Values)
	{
		if (Pair.Key.Equals(TEXT("request"), ESearchCase::CaseSensitive) || Pair.Key.Equals(TEXT("matchid"), ESearchCase::CaseSensitive))
		{
			continue;
		}
		SetColumn(Table, Row, ColumnName(Pair.Key), ValueLiteral(Pair.Value));
	}
}

void BuildMatchTables(const FString& MatchId, const FString& EndedUtc,
	const FString& GameMode, const FString& MapName, const FString& ServerName,
	const TMap<FString, FPlayerMatchData>& Players, const TSharedRef<FJsonObject>& UpdateMatch,
	TArray<FStatSQLDbTable>& OutTables)
{
	// KEEP IN STEP with the HTTP chain in MutStatSQL.cpp: the same builders, so a
	// column always holds what the request field of that name holds.
	const FString MatchIdLiteral = TextLiteral(MatchId);

	// One row: what insert_match and update_match say about the match
	{
		FStatSQLDbTable Table;
		Table.Name = TEXT("StatSQL_Match");
		TArray<FString>& Row = Table.Rows[Table.Rows.AddDefaulted()];
		SetColumn(Table, Row, TEXT("match_id"), MatchIdLiteral);
		SetColumn(Table, Row, TEXT("ended_utc"), TextLiteral(EndedUtc));
		AddBodyColumns(Table, Row, StatSQLJson::BuildInsertMatch(GameMode, MapName, ServerName));
		SetColumn(Table, Row, TEXT("player_count"), FString::FromInt(Players.Num()));
		AddBodyColumns(Table, Row, UpdateMatch);
		OutTables.Add(MoveTemp(Table));
	}

	// One row per player: the name the player had in this match
	{
		FStatSQLDbTable Table;
		Table.Name = TEXT("StatSQL_Player");
		for (const auto& Pair : Players)
		{
			TArray<FString>& Row = Table.Rows[Table.Rows.AddDefaulted()];
			SetColumn(Table, Row, TEXT("match_id"), MatchIdLiteral);
			AddBodyColumns(Table, Row, StatSQLJson::BuildInsertPlayer(Pair.Value.StatsID, Pair.Value.PlayerName));
		}
		OutTables.Add(MoveTemp(Table));
	}

	// One row per player in each stat table
	struct FPerPlayerTable
	{
		const TCHAR* Name;
		TSharedRef<FJsonObject> (*Build)(const FString&, const FPlayerMatchData&);
		bool bFlagModesOnly;
	};
	const FPerPlayerTable PerPlayerTables[] = {
		{ TEXT("StatSQL_MatchStats"), &StatSQLJson::BuildInsertMatchStats, false },
		{ TEXT("StatSQL_ItemStats"), &StatSQLJson::BuildInsertItem, false },
		{ TEXT("StatSQL_WeaponStats"), &StatSQLJson::BuildInsertWeapon, false },
		{ TEXT("StatSQL_AccuracyStats"), &StatSQLJson::BuildInsertAccuracy, false },
		{ TEXT("StatSQL_MovementStats"), &StatSQLJson::BuildInsertMovement, false },
		{ TEXT("StatSQL_FlagStats"), &StatSQLJson::BuildInsertFlagStats, true },
	};
	const bool bFlagMode = StatSQLJson::IsFlagGameMode(GameMode);
	for (const FPerPlayerTable& Source : PerPlayerTables)
	{
		if (Source.bFlagModesOnly && !bFlagMode)
		{
			continue;
		}
		FStatSQLDbTable Table;
		Table.Name = Source.Name;
		for (const auto& Pair : Players)
		{
			TArray<FString>& Row = Table.Rows[Table.Rows.AddDefaulted()];
			SetColumn(Table, Row, TEXT("match_id"), MatchIdLiteral);
			AddBodyColumns(Table, Row, Source.Build(MatchId, Pair.Value));
		}
		OutTables.Add(MoveTemp(Table));
	}
}

FString CreateTableSql(const FStatSQLDbTable& Table)
{
	// No column types: SQLite stores each value with its own type
	FString Sql = FString::Printf(TEXT("CREATE TABLE IF NOT EXISTS \"%s\" ("), *Table.Name);
	for (int32 Index = 0; Index < Table.Columns.Num(); ++Index)
	{
		if (Index > 0)
		{
			Sql += TEXT(", ");
		}
		Sql += FString::Printf(TEXT("\"%s\""), *Table.Columns[Index]);
	}
	Sql += TEXT(")");
	return Sql;
}

FString AddColumnSql(const FString& TableName, const FString& Column)
{
	return FString::Printf(TEXT("ALTER TABLE \"%s\" ADD COLUMN \"%s\""), *TableName, *Column);
}

FString InsertSql(const FStatSQLDbTable& Table, int32 FirstRow, int32 RowCount)
{
	FString Sql = FString::Printf(TEXT("INSERT INTO \"%s\" ("), *Table.Name);
	for (int32 Index = 0; Index < Table.Columns.Num(); ++Index)
	{
		if (Index > 0)
		{
			Sql += TEXT(", ");
		}
		Sql += FString::Printf(TEXT("\"%s\""), *Table.Columns[Index]);
	}
	Sql += TEXT(") VALUES ");

	const int32 EndRow = FMath::Min(FirstRow + RowCount, Table.Rows.Num());
	for (int32 RowIndex = FirstRow; RowIndex < EndRow; ++RowIndex)
	{
		const TArray<FString>& Row = Table.Rows[RowIndex];
		Sql += (RowIndex > FirstRow) ? TEXT(", (") : TEXT("(");
		for (int32 Index = 0; Index < Table.Columns.Num(); ++Index)
		{
			if (Index > 0)
			{
				Sql += TEXT(", ");
			}
			// A row built before a later row added a column is short; that slot is NULL
			if (Row.IsValidIndex(Index) && !Row[Index].IsEmpty())
			{
				Sql += Row[Index];
			}
			else
			{
				Sql += TEXT("NULL");
			}
		}
		Sql += TEXT(")");
	}
	return Sql;
}

bool WriteTables(const TArray<FStatSQLDbTable>& Tables, const FExec& Exec,
	TMap<FString, TArray<FString>>& KnownColumns, FString& OutError)
{
	// The game opens its database with no busy timeout, and hub instances are separate
	// processes sharing the one file. The pragma answers with a row of no interest.
	Exec(TEXT("PRAGMA busy_timeout=5000"), nullptr);

	if (!Exec(TEXT("BEGIN IMMEDIATE"), nullptr))
	{
		OutError = TEXT("could not start a transaction (this build has no game database, or it is locked)");
		return false;
	}

	TMap<FString, TArray<FString>> NewlyKnown;
	bool bOk = true;
	for (const FStatSQLDbTable& Table : Tables)
	{
		if (Table.Rows.Num() == 0)
		{
			continue;
		}

		// Create the table and add any column it lacks. Every statement costs the
		// server memory it never gets back, so this is skipped while the process
		// already knows that the table has every column this match needs.
		const TArray<FString>* Known = KnownColumns.Find(Table.Name);
		bool bPrepared = (Known != nullptr);
		for (int32 Index = 0; Index < Table.Columns.Num() && bPrepared; ++Index)
		{
			bPrepared = Known->Contains(Table.Columns[Index]);
		}
		if (!bPrepared)
		{
			TArray<TArray<FString>> Info;
			bOk = Exec(CreateTableSql(Table), nullptr)
				&& Exec(FString::Printf(TEXT("PRAGMA table_info(\"%s\")"), *Table.Name), &Info);

			// table_info answers one row per column: its number, then its name
			TArray<FString> Existing;
			for (const TArray<FString>& InfoRow : Info)
			{
				if (InfoRow.Num() > 1)
				{
					Existing.Add(InfoRow[1]);
				}
			}
			for (int32 Index = 0; Index < Table.Columns.Num() && bOk; ++Index)
			{
				if (!Existing.Contains(Table.Columns[Index]))
				{
					bOk = Exec(AddColumnSql(Table.Name, Table.Columns[Index]), nullptr);
					Existing.Add(Table.Columns[Index]);
				}
			}
			if (!bOk)
			{
				OutError = FString::Printf(TEXT("could not create or widen table %s"), *Table.Name);
				break;
			}
			NewlyKnown.Add(Table.Name, Existing);
		}

		for (int32 FirstRow = 0; FirstRow < Table.Rows.Num() && bOk; FirstRow += RowsPerInsert)
		{
			bOk = Exec(InsertSql(Table, FirstRow, RowsPerInsert), nullptr);
		}
		if (!bOk)
		{
			OutError = FString::Printf(TEXT("could not insert into %s"), *Table.Name);
			break;
		}
	}

	if (bOk && !Exec(TEXT("COMMIT"), nullptr))
	{
		bOk = false;
		OutError = TEXT("could not commit");
	}
	if (!bOk)
	{
		// Table changes are part of the transaction, so nothing new is remembered
		Exec(TEXT("ROLLBACK"), nullptr);
		return false;
	}

	for (const auto& Pair : NewlyKnown)
	{
		KnownColumns.Add(Pair.Key, Pair.Value);
	}
	return true;
}

} // namespace StatSQLDb
