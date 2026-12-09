#include "StatSQLTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStatSQLDbTablesTest, "StatSQL.Database.MatchTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
	// Stands in for the game database: remembers which tables and columns exist,
	// records every statement, and can be told to fail one.
	struct FStatSQLFakeDb
	{
		TMap<FString, TArray<FString>> Schema;
		TArray<FString> Ran;
		FString FailOn;

		// The names inside double quotes: the table first, then the columns
		static TArray<FString> QuotedNames(const FString& Sql)
		{
			TArray<FString> Parts;
			Sql.ParseIntoArray(Parts, TEXT("\""), false);
			TArray<FString> Names;
			for (int32 Index = 1; Index < Parts.Num(); Index += 2)
			{
				Names.Add(Parts[Index]);
			}
			return Names;
		}

		bool Exec(const FString& Sql, TArray<TArray<FString>>* OutRows)
		{
			Ran.Add(Sql);
			if (!FailOn.IsEmpty() && Sql.StartsWith(FailOn))
			{
				return false;
			}

			const TArray<FString> Names = QuotedNames(Sql);
			if (Sql.StartsWith(TEXT("CREATE TABLE IF NOT EXISTS ")) && Names.Num() > 0 && !Schema.Contains(Names[0]))
			{
				TArray<FString> Columns = Names;
				Columns.RemoveAt(0);
				Schema.Add(Names[0], Columns);
			}
			else if (Sql.StartsWith(TEXT("ALTER TABLE ")) && Names.Num() == 2 && Schema.Contains(Names[0]))
			{
				Schema[Names[0]].Add(Names[1]);
			}
			else if (Sql.StartsWith(TEXT("PRAGMA table_info(")) && Names.Num() == 1 && OutRows != nullptr && Schema.Contains(Names[0]))
			{
				const TArray<FString>& Columns = Schema[Names[0]];
				for (int32 Index = 0; Index < Columns.Num(); ++Index)
				{
					TArray<FString> Row;
					Row.Add(FString::FromInt(Index));
					Row.Add(Columns[Index]);
					OutRows->Add(Row);
				}
			}
			return true;
		}

		int32 Count(const FString& Prefix) const
		{
			int32 Found = 0;
			for (const FString& Sql : Ran)
			{
				if (Sql.StartsWith(Prefix))
				{
					++Found;
				}
			}
			return Found;
		}
	};

	int32 CountChar(const FString& Text, TCHAR Wanted)
	{
		int32 Found = 0;
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			if (Text[Index] == Wanted)
			{
				++Found;
			}
		}
		return Found;
	}

	int32 CountText(const FString& Text, const FString& Wanted)
	{
		int32 Found = 0;
		int32 From = Text.Find(Wanted, ESearchCase::CaseSensitive);
		while (From != INDEX_NONE)
		{
			++Found;
			From = Text.Find(Wanted, ESearchCase::CaseSensitive, ESearchDir::FromStart, From + Wanted.Len());
		}
		return Found;
	}
}

bool FStatSQLDbTablesTest::RunTest(const FString& Parameters)
{
	// ---- literals ----
	TestEqual(TEXT("An empty string is an empty literal"), StatSQLDb::TextLiteral(TEXT("")), FString(TEXT("''")));
	TestEqual(TEXT("Text is written as the hex of its UTF-8 bytes"), StatSQLDb::TextLiteral(TEXT("Ab")), FString(TEXT("CAST(X'4162' AS TEXT)")));
	// A quote and a non-ASCII letter: neither reaches the SQL as itself
	const TCHAR Awkward[] = { TEXT('O'), TEXT('\''), 0x00E5, 0 };
	TestEqual(TEXT("A quote and a non-ASCII letter are hex too"), StatSQLDb::TextLiteral(Awkward), FString(TEXT("CAST(X'4f27c3a5' AS TEXT)")));

	TestEqual(TEXT("A whole number has no decimal point"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNumber(12))), FString(TEXT("12")));
	TestEqual(TEXT("A fraction is kept"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNumber(42.5))), FString(TEXT("42.5")));
	TestEqual(TEXT("A long number keeps all its digits"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNumber(1234567.25))), FString(TEXT("1234567.25")));
	TestEqual(TEXT("A negative number"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNumber(-1))), FString(TEXT("-1")));
	TestEqual(TEXT("JSON null is NULL"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNull())), FString(TEXT("NULL")));
	TestEqual(TEXT("A missing value is NULL"), StatSQLDb::ValueLiteral(TSharedPtr<FJsonValue>()), FString(TEXT("NULL")));
	TestEqual(TEXT("true is 1"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueBoolean(true))), FString(TEXT("1")));
	TestEqual(TEXT("false is 0"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueBoolean(false))), FString(TEXT("0")));
	const uint64 InfinityBits = 0x7FF0000000000000ull;
	double Infinity = 0.0;
	FMemory::Memcpy(&Infinity, &InfinityBits, sizeof(Infinity));
	TestEqual(TEXT("Infinity is not SQL, so it is NULL"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueNumber(Infinity))), FString(TEXT("NULL")));
	TArray<TSharedPtr<FJsonValue>> NoValues;
	TestEqual(TEXT("An array is stored as its JSON text"), StatSQLDb::ValueLiteral(MakeShareable(new FJsonValueArray(NoValues))), StatSQLDb::TextLiteral(TEXT("[]")));

	TestEqual(TEXT("A plain key is its own column name"), StatSQLDb::ColumnName(TEXT("team_index")), FString(TEXT("team_index")));
	TestEqual(TEXT("Other characters become underscores"), StatSQLDb::ColumnName(TEXT("a b\"c;")), FString(TEXT("a_b_c_")));
	TestEqual(TEXT("A leading digit gets a prefix"), StatSQLDb::ColumnName(TEXT("1st")), FString(TEXT("c_1st")));

	// ---- tables for a free-for-all match: nobody has a team ----
	TMap<FString, FPlayerMatchData> Players;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FPlayerMatchData Player;
		Player.StatsID = FString::Printf(TEXT("player%d"), Index);
		Player.PlayerName = Index == 0 ? FString(Awkward) : FString(TEXT("Bravo"));
		Player.Kills = 3 + Index;
		Player.Deaths = 2;
		Players.Add(Player.StatsID, Player);
	}
	const TMap<int32, int32> NoTeamScores;
	const FString MatchId = TEXT("20261208-153012_DM-Chill_1a2b3c4d");
	const FString MatchIdLiteral = StatSQLDb::TextLiteral(MatchId);
	auto UpdateMatch = StatSQLJson::BuildUpdateMatch(MatchId, 0, 0, 0, 0, 0, 0, 0.f, 0.f, TEXT("TimeLimit=600"), TEXT(""));
	StatSQLJson::AddTeamScores(UpdateMatch, NoTeamScores, Players);

	TArray<FStatSQLDbTable> Tables;
	StatSQLDb::BuildMatchTables(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"), TEXT("DM-Chill"),
		TEXT("Test Hub"), Players, UpdateMatch, Tables);

	const TCHAR* ExpectedTables[] = {
		TEXT("StatSQL_Match"), TEXT("StatSQL_Player"), TEXT("StatSQL_MatchStats"), TEXT("StatSQL_ItemStats"),
		TEXT("StatSQL_WeaponStats"), TEXT("StatSQL_AccuracyStats"), TEXT("StatSQL_MovementStats")
	};
	const int32 ExpectedTableCount = int32(ARRAY_COUNT(ExpectedTables));
	TestEqual(TEXT("Seven tables outside flag modes"), Tables.Num(), ExpectedTableCount);
	if (Tables.Num() != ExpectedTableCount)
	{
		return true;
	}
	for (int32 TableIndex = 0; TableIndex < Tables.Num(); ++TableIndex)
	{
		const FStatSQLDbTable& Table = Tables[TableIndex];
		TestEqual(FString::Printf(TEXT("Name of table %d"), TableIndex), Table.Name, FString(ExpectedTables[TableIndex]));
		TestEqual(Table.Name + TEXT(": first column"), Table.Columns[0], FString(TEXT("match_id")));
		TestFalse(Table.Name + TEXT(": no request column"), Table.Columns.Contains(FString(TEXT("request"))));
		TestFalse(Table.Name + TEXT(": no matchid column"), Table.Columns.Contains(FString(TEXT("matchid"))));
		TestEqual(Table.Name + TEXT(": row count"), Table.Rows.Num(), TableIndex == 0 ? 1 : Players.Num());
		for (const TArray<FString>& Row : Table.Rows)
		{
			TestEqual(Table.Name + TEXT(": every row carries the match id"), Row[0], MatchIdLiteral);
			TestEqual(Table.Name + TEXT(": every row has a value for every column"), Row.Num(), Table.Columns.Num());
		}
		// SQLite compares column names without regard to case, and so does FString
		for (int32 First = 0; First < Table.Columns.Num(); ++First)
		{
			for (int32 Second = First + 1; Second < Table.Columns.Num(); ++Second)
			{
				TestFalse(Table.Name + TEXT(": column names differ by more than case"), Table.Columns[First] == Table.Columns[Second]);
			}
		}
	}

	// Every field of a request body is a column of its table
	const FPlayerMatchData& FirstPlayer = Players[TEXT("player0")];
	const TSharedRef<FJsonObject> Bodies[] = {
		StatSQLJson::BuildInsertMatchStats(MatchId, FirstPlayer), StatSQLJson::BuildInsertItem(MatchId, FirstPlayer),
		StatSQLJson::BuildInsertWeapon(MatchId, FirstPlayer), StatSQLJson::BuildInsertAccuracy(MatchId, FirstPlayer),
		StatSQLJson::BuildInsertMovement(MatchId, FirstPlayer)
	};
	for (int32 BodyIndex = 0; BodyIndex < int32(ARRAY_COUNT(Bodies)); ++BodyIndex)
	{
		const FStatSQLDbTable& Table = Tables[2 + BodyIndex];
		TestEqual(Table.Name + TEXT(": one column per body field, less request and matchid, plus match_id"),
			Table.Columns.Num(), Bodies[BodyIndex]->Values.Num() - 1);
		for (const auto& Pair : Bodies[BodyIndex]->Values)
		{
			if (Pair.Key != TEXT("request") && Pair.Key != TEXT("matchid"))
			{
				TestTrue(Table.Name + TEXT(": has column ") + Pair.Key, Table.Columns.Contains(Pair.Key));
			}
		}
	}

	// The match row: no teams means NULL scores and an empty team list
	const FStatSQLDbTable& Match = Tables[0];
	const TCHAR* MatchColumns[] = { TEXT("ended_utc"), TEXT("gamemode"), TEXT("gamemap"), TEXT("servername"),
		TEXT("player_count"), TEXT("redkills"), TEXT("gameoptions"), TEXT("team_scores"), TEXT("redscore"), TEXT("bluescore") };
	for (const TCHAR* Column : MatchColumns)
	{
		TestTrue(FString(TEXT("StatSQL_Match has column ")) + Column, Match.Columns.Contains(FString(Column)));
	}
	TestFalse(TEXT("No replay id means no replayid column"), Match.Columns.Contains(FString(TEXT("replayid"))));
	if (Match.Columns.Contains(FString(TEXT("redscore"))) && Match.Columns.Contains(FString(TEXT("team_scores"))))
	{
		TestEqual(TEXT("No Red team: redscore is NULL"), Match.Rows[0][Match.Columns.IndexOfByKey(FString(TEXT("redscore")))], FString(TEXT("NULL")));
		TestEqual(TEXT("No teams: team_scores is an empty list"), Match.Rows[0][Match.Columns.IndexOfByKey(FString(TEXT("team_scores")))], StatSQLDb::TextLiteral(TEXT("[]")));
		TestEqual(TEXT("Player count"), Match.Rows[0][Match.Columns.IndexOfByKey(FString(TEXT("player_count")))], FString(TEXT("2")));
		TestEqual(TEXT("Map name"), Match.Rows[0][Match.Columns.IndexOfByKey(FString(TEXT("gamemap")))], StatSQLDb::TextLiteral(TEXT("DM-Chill")));
	}

	// A player without a team: empty team name, team_index -1
	const FStatSQLDbTable& MatchStats = Tables[2];
	const int32 PlayerIdColumn = MatchStats.Columns.IndexOfByKey(FString(TEXT("playerid")));
	const int32 TeamColumn = MatchStats.Columns.IndexOfByKey(FString(TEXT("team")));
	const int32 TeamIndexColumn = MatchStats.Columns.IndexOfByKey(FString(TEXT("team_index")));
	const int32 KillsColumn = MatchStats.Columns.IndexOfByKey(FString(TEXT("kills")));
	TestTrue(TEXT("StatSQL_MatchStats has playerid, team, team_index and kills"),
		PlayerIdColumn != INDEX_NONE && TeamColumn != INDEX_NONE && TeamIndexColumn != INDEX_NONE && KillsColumn != INDEX_NONE);
	if (PlayerIdColumn != INDEX_NONE && TeamColumn != INDEX_NONE && TeamIndexColumn != INDEX_NONE && KillsColumn != INDEX_NONE)
	{
		int32 Found = 0;
		for (const TArray<FString>& Row : MatchStats.Rows)
		{
			if (Row[PlayerIdColumn] == StatSQLDb::TextLiteral(TEXT("player1")))
			{
				++Found;
				TestEqual(TEXT("No team: empty team name"), Row[TeamColumn], FString(TEXT("''")));
				TestEqual(TEXT("No team: team_index -1"), Row[TeamIndexColumn], FString(TEXT("-1")));
				TestEqual(TEXT("Kills of the second player"), Row[KillsColumn], FString(TEXT("4")));
			}
		}
		TestEqual(TEXT("One stats row for player1"), Found, 1);
	}

	// ---- the SQL itself ----
	const FStatSQLDbTable& PlayerTable = Tables[1];
	TestEqual(TEXT("CREATE TABLE names every column and no type"), StatSQLDb::CreateTableSql(PlayerTable),
		FString(TEXT("CREATE TABLE IF NOT EXISTS \"StatSQL_Player\" (\"match_id\", \"playerid\", \"playername\")")));
	TestEqual(TEXT("ADD COLUMN"), StatSQLDb::AddColumnSql(TEXT("StatSQL_Player"), TEXT("clan")),
		FString(TEXT("ALTER TABLE \"StatSQL_Player\" ADD COLUMN \"clan\"")));
	const FString InsertBoth = StatSQLDb::InsertSql(PlayerTable, 0, 50);
	TestTrue(TEXT("INSERT names the columns"), InsertBoth.StartsWith(TEXT("INSERT INTO \"StatSQL_Player\" (\"match_id\", \"playerid\", \"playername\") VALUES (CAST(X'")));
	// "), (" only ever stands between two rows
	TestEqual(TEXT("Two rows in one INSERT"), CountText(InsertBoth, TEXT("), (")), 1);
	TestEqual(TEXT("Six text values, each written as a CAST"), CountText(InsertBoth, TEXT("CAST(X'")), 6);
	// Three text values in each of two rows, two quotes around each hex string, and none from the name
	TestEqual(TEXT("The only quotes are the ones around hex strings"), CountChar(InsertBoth, TEXT('\'')), 12);
	for (int32 Index = 0; Index < InsertBoth.Len(); ++Index)
	{
		if (InsertBoth[Index] > 126 || InsertBoth[Index] < 32)
		{
			AddError(TEXT("The SQL holds a character outside printable ASCII"));
			break;
		}
	}
	TestTrue(TEXT("The awkward name is in the INSERT as hex"), InsertBoth.Contains(StatSQLDb::TextLiteral(Awkward)));
	TestFalse(TEXT("A one-row INSERT has no second row"), StatSQLDb::InsertSql(PlayerTable, 1, 50).Contains(TEXT("), (")));
	TestFalse(TEXT("The row count is honoured"), StatSQLDb::InsertSql(PlayerTable, 0, 1).Contains(TEXT("), (")));

	// A row that is short of a column added later is padded with NULL
	FStatSQLDbTable Ragged;
	Ragged.Name = TEXT("T");
	Ragged.Columns.Add(TEXT("a"));
	Ragged.Columns.Add(TEXT("b"));
	Ragged.Rows.AddDefaulted(2);
	Ragged.Rows[0].Add(TEXT("1"));
	Ragged.Rows[1].Add(TEXT("2"));
	Ragged.Rows[1].Add(TEXT("3"));
	TestEqual(TEXT("A short row is padded with NULL"), StatSQLDb::InsertSql(Ragged, 0, 50),
		FString(TEXT("INSERT INTO \"T\" (\"a\", \"b\") VALUES (1, NULL), (2, 3)")));

	// ---- a flag mode adds the flag stats table ----
	TArray<FStatSQLDbTable> FlagTables;
	StatSQLDb::BuildMatchTables(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTCTFGameMode"), TEXT("CTF-Pistola"),
		TEXT("Test Hub"), Players, UpdateMatch, FlagTables);
	TestEqual(TEXT("Eight tables in a flag mode"), FlagTables.Num(), 8);
	if (FlagTables.Num() == 8)
	{
		TestEqual(TEXT("The last one is the flag stats"), FlagTables[7].Name, FString(TEXT("StatSQL_FlagStats")));
		TestEqual(TEXT("One flag stats row per player"), FlagTables[7].Rows.Num(), Players.Num());
		TestTrue(TEXT("Flag stats has FlagCaps"), FlagTables[7].Columns.Contains(FString(TEXT("FlagCaps"))));
	}

	// ---- writing: a fresh database ----
	FStatSQLFakeDb Fresh;
	TMap<FString, TArray<FString>> Ready;
	FString Error;
	const StatSQLDb::FExec FreshExec = [&Fresh](const FString& Sql, TArray<TArray<FString>>* OutRows) { return Fresh.Exec(Sql, OutRows); };
	TestTrue(TEXT("A fresh database is written"), StatSQLDb::WriteTables(Tables, FreshExec, Ready, Error));
	TestTrue(TEXT("Starts by setting the busy timeout and opening a transaction"),
		Fresh.Ran.Num() > 2 && Fresh.Ran[0] == TEXT("PRAGMA busy_timeout=5000") && Fresh.Ran[1] == TEXT("BEGIN IMMEDIATE"));
	TestEqual(TEXT("Ends with a commit"), Fresh.Ran.Last(), FString(TEXT("COMMIT")));
	TestEqual(TEXT("One CREATE TABLE per table"), Fresh.Count(TEXT("CREATE TABLE IF NOT EXISTS ")), 7);
	TestEqual(TEXT("One INSERT per table"), Fresh.Count(TEXT("INSERT INTO ")), 7);
	TestEqual(TEXT("No column to add to a table just created"), Fresh.Count(TEXT("ALTER TABLE ")), 0);
	TestEqual(TEXT("No rollback"), Fresh.Count(TEXT("ROLLBACK")), 0);
	TestEqual(TEXT("All seven tables remembered as prepared"), Ready.Num(), 7);

	// ---- writing: the next match in the same process skips the table checks ----
	const int32 RanBefore = Fresh.Ran.Num();
	TestTrue(TEXT("A second match is written"), StatSQLDb::WriteTables(Tables, FreshExec, Ready, Error));
	TestEqual(TEXT("Timeout, begin, seven inserts, commit"), Fresh.Ran.Num() - RanBefore, 10);
	TestEqual(TEXT("Tables are created once"), Fresh.Count(TEXT("CREATE TABLE IF NOT EXISTS ")), 7);

	// ---- writing: a match that brings a new field widens its table once; after that
	// matches with and without the field need no further look at the tables ----
	auto UpdateWithReplay = StatSQLJson::BuildUpdateMatch(MatchId, 0, 0, 0, 0, 0, 0, 0.f, 0.f, TEXT("TimeLimit=600"), TEXT("replay-1"));
	StatSQLJson::AddTeamScores(UpdateWithReplay, NoTeamScores, Players);
	TArray<FStatSQLDbTable> ReplayTables;
	StatSQLDb::BuildMatchTables(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"), TEXT("DM-Chill"),
		TEXT("Test Hub"), Players, UpdateWithReplay, ReplayTables);
	TestTrue(TEXT("A match with a replay id is written"), StatSQLDb::WriteTables(ReplayTables, FreshExec, Ready, Error));
	TestEqual(TEXT("The replayid column is added"), Fresh.Count(TEXT("ALTER TABLE \"StatSQL_Match\" ADD COLUMN \"replayid\"")), 1);
	TestEqual(TEXT("Only the match table was looked at again"), Fresh.Count(TEXT("PRAGMA table_info(")), 8);
	TestTrue(TEXT("A match without a replay id is written"), StatSQLDb::WriteTables(Tables, FreshExec, Ready, Error));
	TestTrue(TEXT("And one with a replay id again"), StatSQLDb::WriteTables(ReplayTables, FreshExec, Ready, Error));
	TestEqual(TEXT("Neither needed another look at the tables"), Fresh.Count(TEXT("PRAGMA table_info(")), 8);
	TestEqual(TEXT("No column is added twice"), Fresh.Count(TEXT("ALTER TABLE ")), 1);

	// ---- writing: a database from an older build gains the missing column ----
	FStatSQLFakeDb Older;
	TArray<FString> OldPlayerColumns;
	OldPlayerColumns.Add(TEXT("match_id"));
	OldPlayerColumns.Add(TEXT("PLAYERID"));
	Older.Schema.Add(TEXT("StatSQL_Player"), OldPlayerColumns);
	TMap<FString, TArray<FString>> OlderReady;
	const StatSQLDb::FExec OlderExec = [&Older](const FString& Sql, TArray<TArray<FString>>* OutRows) { return Older.Exec(Sql, OutRows); };
	TestTrue(TEXT("An older database is written"), StatSQLDb::WriteTables(Tables, OlderExec, OlderReady, Error));
	TestEqual(TEXT("Exactly one column is added"), Older.Count(TEXT("ALTER TABLE ")), 1);
	TestEqual(TEXT("It is the missing one"), Older.Count(TEXT("ALTER TABLE \"StatSQL_Player\" ADD COLUMN \"playername\"")), 1);

	// ---- writing: a failed statement rolls everything back ----
	FStatSQLFakeDb Failing;
	Failing.FailOn = TEXT("INSERT INTO \"StatSQL_WeaponStats\"");
	TMap<FString, TArray<FString>> FailingReady;
	const StatSQLDb::FExec FailingExec = [&Failing](const FString& Sql, TArray<TArray<FString>>* OutRows) { return Failing.Exec(Sql, OutRows); };
	Error.Empty();
	TestFalse(TEXT("A failed insert fails the write"), StatSQLDb::WriteTables(Tables, FailingExec, FailingReady, Error));
	TestTrue(TEXT("The error names the table"), Error.Contains(TEXT("StatSQL_WeaponStats")));
	TestEqual(TEXT("The transaction is rolled back"), Failing.Ran.Last(), FString(TEXT("ROLLBACK")));
	TestEqual(TEXT("Nothing is committed"), Failing.Count(TEXT("COMMIT")), 0);
	TestEqual(TEXT("No later table is touched"), Failing.Count(TEXT("INSERT INTO \"StatSQL_AccuracyStats\"")), 0);
	TestEqual(TEXT("Nothing is remembered as prepared after a rollback"), FailingReady.Num(), 0);

	// ---- writing: no transaction, no write ----
	FStatSQLFakeDb Locked;
	Locked.FailOn = TEXT("BEGIN");
	TMap<FString, TArray<FString>> LockedReady;
	const StatSQLDb::FExec LockedExec = [&Locked](const FString& Sql, TArray<TArray<FString>>* OutRows) { return Locked.Exec(Sql, OutRows); };
	TestFalse(TEXT("No transaction means no write"), StatSQLDb::WriteTables(Tables, LockedExec, LockedReady, Error));
	TestEqual(TEXT("Nothing runs after a failed BEGIN"), Locked.Ran.Num(), 2);

	// ---- more players than fit in one INSERT ----
	TMap<FString, FPlayerMatchData> Crowd;
	for (int32 Index = 0; Index < 51; ++Index)
	{
		FPlayerMatchData Player;
		Player.StatsID = FString::Printf(TEXT("crowd%d"), Index);
		Player.PlayerName = Player.StatsID;
		Crowd.Add(Player.StatsID, Player);
	}
	TArray<FStatSQLDbTable> CrowdTables;
	StatSQLDb::BuildMatchTables(MatchId, TEXT("2026-12-08T15:30:12.000Z"), TEXT("UTDMGameMode"), TEXT("DM-Chill"),
		TEXT("Test Hub"), Crowd, UpdateMatch, CrowdTables);
	FStatSQLFakeDb CrowdDb;
	TMap<FString, TArray<FString>> CrowdReady;
	const StatSQLDb::FExec CrowdExec = [&CrowdDb](const FString& Sql, TArray<TArray<FString>>* OutRows) { return CrowdDb.Exec(Sql, OutRows); };
	TestTrue(TEXT("A crowded match is written"), StatSQLDb::WriteTables(CrowdTables, CrowdExec, CrowdReady, Error));
	TestEqual(TEXT("51 players take two INSERTs per player table"), CrowdDb.Count(TEXT("INSERT INTO \"StatSQL_Player\"")), 2);
	TestEqual(TEXT("The match row still takes one"), CrowdDb.Count(TEXT("INSERT INTO \"StatSQL_Match\"")), 1);
	return true;
}
#endif
