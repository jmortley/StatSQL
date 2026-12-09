#include "StatSQLTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStatSQLMatchFileTest, "StatSQL.Serialization.MatchFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStatSQLMatchFileTest::RunTest(const FString& Parameters)
{
	// Free-for-all: PS->Team is null, so TeamIndex stays -1, and GS->Teams is
	// empty, so there are no team scores to cache.
	TMap<FString, FPlayerMatchData> Players;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FPlayerMatchData Player;
		Player.StatsID = FString::Printf(TEXT("player%d"), Index);
		Player.PlayerName = FString::Printf(TEXT("Player %d"), Index);
		Player.Kills = 3 + Index;
		Player.Deaths = 2;
		Players.Add(Player.StatsID, Player);
	}
	TArray<FTimelineEvent> Timeline;
	FTimelineEvent Kill;
	Kill.EventType = TEXT("kill");
	Kill.ActorID = TEXT("player0");
	Kill.TargetID = TEXT("player1");
	Timeline.Add(Kill);
	const TArray<FDamageLogEntry> NoDamage;
	const TMap<int32, int32> NoTeamScores;

	const FString MatchId = StatSQLJson::MakeLocalMatchId(FDateTime(2026, 12, 8, 15, 30, 12), TEXT("DM-Chill"), FGuid(0x1A2B3C4D, 0, 0, 0));
	TestEqual(TEXT("Match id is time, map and 8 hex digits"), MatchId, FString(TEXT("20261208-153012_DM-Chill_1a2b3c4d")));
	TestEqual(TEXT("Unsafe map characters are replaced"),
		StatSQLJson::MakeLocalMatchId(FDateTime(2026, 1, 2), TEXT("DM a/b..%"), FGuid(0xFFFFFFFF, 0, 0, 0)),
		FString(TEXT("20260102-000000_DM_a_b____ffffffff")));

	auto UpdateMatch = StatSQLJson::BuildUpdateMatch(MatchId, 0, 0, 0, 0, 0, 0, 0.f, 0.f, TEXT("TimeLimit=600"), TEXT(""));
	StatSQLJson::AddTeamScores(UpdateMatch, NoTeamScores, Players);
	auto File = StatSQLJson::BuildMatchFile(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"),
		TEXT("DM-Chill"), TEXT("Test Hub"), Players, Timeline, NoDamage, UpdateMatch);

	TestEqual(TEXT("Format tag"), File->GetStringField(TEXT("format")), FString(TEXT("statsql-match")));
	TestEqual(TEXT("Match id in header"), File->GetStringField(TEXT("match_id")), MatchId);
	TestEqual(TEXT("Player count"), int32(File->GetNumberField(TEXT("player_count"))), 2);
	TestEqual(TEXT("The caller's timeline is left alone"), Timeline.Num(), 1);

	// insert_match, then six per-player steps, kill feed, timeline, update_match.
	// No flag stats (not a flag mode) and no damage feed (nothing logged).
	const TCHAR* ExpectedPaths[] = {
		TEXT("/json_entry/"),
		TEXT("/json_entry/"), TEXT("/json_entry/"),
		TEXT("/json_entry/"), TEXT("/json_entry/"),
		TEXT("/json_entry/"), TEXT("/json_entry/"),
		TEXT("/weapon_entry/"), TEXT("/weapon_entry/"),
		TEXT("/weapon_entry/"), TEXT("/weapon_entry/"),
		TEXT("/movement_entry/"), TEXT("/movement_entry/"),
		TEXT("/kill_feed_utpugs/20261208-153012_DM-Chill_1a2b3c4d/"),
		TEXT("/timeline_entry/20261208-153012_DM-Chill_1a2b3c4d/"),
		TEXT("/json_entry/")
	};
	const int32 ExpectedCount = int32(ARRAY_COUNT(ExpectedPaths));
	const TArray<TSharedPtr<FJsonValue>>& Requests = File->GetArrayField(TEXT("requests"));
	TestEqual(TEXT("Request count for a two-player FFA match"), Requests.Num(), ExpectedCount);
	for (int32 Index = 0; Index < FMath::Min(Requests.Num(), ExpectedCount); ++Index)
	{
		TestEqual(FString::Printf(TEXT("Path of request %d"), Index),
			Requests[Index]->AsObject()->GetStringField(TEXT("path")), FString(ExpectedPaths[Index]));
	}
	if (Requests.Num() == 16)
	{
		const TSharedPtr<FJsonObject> InsertMatch = Requests[0]->AsObject()->GetObjectField(TEXT("body"));
		TestEqual(TEXT("First request is insert_match"), InsertMatch->GetStringField(TEXT("request")), FString(TEXT("insert_match")));
		TestFalse(TEXT("insert_match carries no matchid: the backend assigns it"), InsertMatch->HasField(TEXT("matchid")));

		const TSharedPtr<FJsonObject> MatchStats = Requests[3]->AsObject()->GetObjectField(TEXT("body"));
		TestEqual(TEXT("Fourth request is insert_matchstats"), MatchStats->GetStringField(TEXT("request")), FString(TEXT("insert_matchstats")));
		TestEqual(TEXT("Bodies carry the local match id"), MatchStats->GetStringField(TEXT("matchid")), MatchId);
		TestEqual(TEXT("A player without a team has an empty team name"), MatchStats->GetStringField(TEXT("team")), FString(TEXT("")));
		TestEqual(TEXT("A player without a team has team_index -1"), int32(MatchStats->GetNumberField(TEXT("team_index"))), -1);

		const TSharedPtr<FJsonObject> Update = Requests[15]->AsObject()->GetObjectField(TEXT("body"));
		TestEqual(TEXT("Last request is update_match"), Update->GetStringField(TEXT("request")), FString(TEXT("update_match")));
		TestEqual(TEXT("No teams means an empty team_scores list"), Update->GetArrayField(TEXT("team_scores")).Num(), 0);
		TestTrue(TEXT("No Red team means a null redscore"), Update->Values[TEXT("redscore")]->IsNull());
		TestTrue(TEXT("No Blue team means a null bluescore"), Update->Values[TEXT("bluescore")]->IsNull());
	}

	// Every body that names a match names this one. insert_match and insert_player
	// name none, and the two feeds carry the id in their path only.
	int32 BodiesWithMatchId = 0;
	for (int32 Index = 0; Index < Requests.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Body = Requests[Index]->AsObject()->GetObjectField(TEXT("body"));
		if (Body->HasField(TEXT("matchid")))
		{
			++BodiesWithMatchId;
			TestEqual(FString::Printf(TEXT("Match id in the body of request %d"), Index), Body->GetStringField(TEXT("matchid")), MatchId);
		}
	}
	TestEqual(TEXT("Five per-player steps, the timeline and update_match name the match"), BodiesWithMatchId, 5 * Players.Num() + 2);

	const FString Text = StatSQLJson::SerializeCondensed(File);
	TestTrue(TEXT("Condensed output starts with the format tag"), Text.StartsWith(TEXT("{\"format\":\"statsql-match\"")));
	TestFalse(TEXT("Condensed output has no line breaks"), Text.Contains(TEXT("\n")));

	// A match where nothing happened: no kill feed, no damage feed, no timeline.
	const TArray<FTimelineEvent> NoEvents;
	auto QuietFile = StatSQLJson::BuildMatchFile(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"),
		TEXT("DM-Chill"), TEXT("Test Hub"), Players, NoEvents, NoDamage, UpdateMatch);
	TestEqual(TEXT("Request count with no kills, damage or events"),
		QuietFile->GetArrayField(TEXT("requests")).Num(), 1 + 6 * Players.Num() + 1);

	// Logged damage adds the damage feed between the kill feed and the timeline.
	TArray<FDamageLogEntry> Damage;
	FDamageLogEntry Hit;
	Hit.AttackerID = TEXT("player0");
	Hit.VictimID = TEXT("player1");
	Hit.DamageType = TEXT("Rocket");
	Hit.DamageAmount = 55;
	Damage.Add(Hit);
	auto DamageFile = StatSQLJson::BuildMatchFile(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"),
		TEXT("DM-Chill"), TEXT("Test Hub"), Players, Timeline, Damage, UpdateMatch);
	const TArray<TSharedPtr<FJsonValue>>& DamageRequests = DamageFile->GetArrayField(TEXT("requests"));
	TestEqual(TEXT("Request count with a damage feed"), DamageRequests.Num(), 17);
	if (DamageRequests.Num() == 17)
	{
		TestEqual(TEXT("Damage feed follows the kill feed"), DamageRequests[14]->AsObject()->GetStringField(TEXT("path")),
			FString(TEXT("/damage_feed_utpugs/20261208-153012_DM-Chill_1a2b3c4d/")));
		TestEqual(TEXT("Damage feed holds the logged hit"),
			DamageRequests[14]->AsObject()->GetObjectField(TEXT("body"))->GetArrayField(TEXT("damage_feed_utpugs")).Num(), 1);
	}

	// The map part of the id is capped, and an empty map name still gives a usable id.
	FString LongMap;
	for (int32 Index = 0; Index < 80; ++Index)
	{
		LongMap.AppendChar(TEXT('m'));
	}
	TestEqual(TEXT("Long map names are cut to 48 characters"),
		StatSQLJson::MakeLocalMatchId(FDateTime(2026, 1, 2), LongMap, FGuid(1, 0, 0, 0)).Len(), 15 + 1 + 48 + 1 + 8);
	TestEqual(TEXT("An empty map name still gives a usable id"),
		StatSQLJson::MakeLocalMatchId(FDateTime(2026, 1, 2), TEXT(""), FGuid(1, 0, 0, 0)), FString(TEXT("20260102-000000_map_00000001")));

	// A flag mode adds one insert_flag_stats per player, and the carry route
	// reaches the timeline without touching the caller's copy.
	FFlagCarryInstance Carry;
	Carry.CarrierID = TEXT("player0");
	Carry.Result = TEXT("capped");
	Carry.Route.AddDefaulted(2);
	Players[TEXT("player0")].FlagStats.CarryInstances.Add(Carry);
	auto FlagFile = StatSQLJson::BuildMatchFile(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTCTFGameMode"),
		TEXT("CTF-Pistola"), TEXT("Test Hub"), Players, Timeline, NoDamage, UpdateMatch);
	const TArray<TSharedPtr<FJsonValue>>& FlagRequests = FlagFile->GetArrayField(TEXT("requests"));
	TestEqual(TEXT("Request count for a two-player flag match"), FlagRequests.Num(), 18);
	if (FlagRequests.Num() == 18)
	{
		TestEqual(TEXT("Flag stats follow movement"), FlagRequests[13]->AsObject()->GetStringField(TEXT("path")), FString(TEXT("/flag_entry/")));
		const TSharedPtr<FJsonObject> TimelineBody = FlagRequests[16]->AsObject()->GetObjectField(TEXT("body"));
		const TArray<TSharedPtr<FJsonValue>>& Events = TimelineBody->GetArrayField(TEXT("events"));
		TestEqual(TEXT("Timeline holds the kill and the flag carry"), Events.Num(), 2);
		if (Events.Num() == 2)
		{
			TestEqual(TEXT("Carry event is appended last"), Events[1]->AsObject()->GetStringField(TEXT("event_type")), FString(TEXT("flag_carry")));
		}
	}
	TestEqual(TEXT("The caller's timeline is still left alone"), Timeline.Num(), 1);
	return true;
}
#endif
