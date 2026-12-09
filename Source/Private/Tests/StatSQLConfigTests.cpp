#include "StatSQLTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStatSQLModIniUrlTest, "StatSQL.Config.ModIniUrl",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStatSQLModIniUrlTest::RunTest(const FString& Parameters)
{
	const FString Section = TEXT("UTPUGS_STATS");
	const FString Key = TEXT("Url");
	const FString Expected = TEXT("https://stats.example.workers.dev");
	FString Url;

	// The case FConfigFile gets wrong: it would hand back "https:".
	TestTrue(TEXT("Unquoted URL is found"), StatSQLConfig::ReadIniUrl(
		TEXT("[UTPUGS_STATS]\r\nKey=abc\r\nUrl=https://stats.example.workers.dev\r\nSendStats=true\r\n"), Section, Key, Url));
	TestEqual(TEXT("Unquoted URL keeps everything after //"), Url, Expected);

	Url.Empty();
	TestTrue(TEXT("Quoted URL is found"), StatSQLConfig::ReadIniUrl(
		TEXT("[UTPUGS_STATS]\nUrl=\"https://stats.example.workers.dev\"\n"), Section, Key, Url));
	TestEqual(TEXT("Quotes are removed"), Url, Expected);

	Url.Empty();
	TestTrue(TEXT("Spaces, key case and a trailing comment are tolerated"), StatSQLConfig::ReadIniUrl(
		TEXT("[utpugs_stats]\n  url = https://stats.example.workers.dev   // my worker\n"), Section, Key, Url));
	TestEqual(TEXT("Trailing comment is dropped"), Url, Expected);

	Url.Empty();
	TestTrue(TEXT("Only the named section counts"), StatSQLConfig::ReadIniUrl(
		TEXT("[Other]\nUrl=https://wrong.example\n[UTPUGS_STATS]\nUrl=https://stats.example.workers.dev\n[Later]\nUrl=https://also.wrong.example\n"),
		Section, Key, Url));
	TestEqual(TEXT("Value comes from the named section"), Url, Expected);

	Url = TEXT("untouched");
	TestFalse(TEXT("Commented-out lines are not a value"), StatSQLConfig::ReadIniUrl(
		TEXT("[UTPUGS_STATS]\n;Url=https://a.example\n// Url=https://b.example\nUrlExtra=https://c.example\n"), Section, Key, Url));
	TestEqual(TEXT("Output is left alone when the key is absent"), Url, FString(TEXT("untouched")));

	TestTrue(TEXT("An empty value is reported as present"), StatSQLConfig::ReadIniUrl(TEXT("[UTPUGS_STATS]\nUrl=\n"), Section, Key, Url));
	TestTrue(TEXT("An empty value comes back empty"), Url.IsEmpty());

	TestEqual(TEXT("Trailing slash is removed"), StatSQLConfig::NormalizeBaseUrl(TEXT("https://stats.example/")), FString(TEXT("https://stats.example")));
	TestEqual(TEXT("Repeated slashes and blanks are removed"), StatSQLConfig::NormalizeBaseUrl(TEXT("  https://stats.example/api// ")), FString(TEXT("https://stats.example/api")));
	TestEqual(TEXT("The default URL is unchanged"), StatSQLConfig::NormalizeBaseUrl(TEXT("https://ut4stats.com")), FString(TEXT("https://ut4stats.com")));
	return true;
}
#endif
