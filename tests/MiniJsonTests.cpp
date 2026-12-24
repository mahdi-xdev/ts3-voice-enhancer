#include "settings/MiniJson.h"

#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace ts3ve::json;

namespace {
int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void TestRoundTripUtf8AndTypes() {
    Value root = Value::MakeObject();
    root.Set("name", "مهدی ابراهیمی");
    root.Set("quote", "Line1\n\"Quoted\"\\Slash");
    root.Set("enabled", true);
    root.Set("bypass", false);
    root.Set("empty", nullptr);
    root.Set("gain", -12.5);
    root.Set("count", 42);

    const std::string text = Stringify(root, 2);
    const auto parsed = Parse(text);
    Check(parsed.ok, "Round-trip JSON should parse cleanly");
    Check(parsed.root.IsObject(), "Root should be object");
    Check(parsed.root.Find("name") && parsed.root.Find("name")->AsString() == "مهدی ابراهیمی", "UTF-8 Persian text round-trip");
    Check(parsed.root.Find("quote") && parsed.root.Find("quote")->AsString() == "Line1\n\"Quoted\"\\Slash", "Escaped string round-trip");
    Check(parsed.root.Find("enabled") && parsed.root.Find("enabled")->AsBool() == true, "Bool true round-trip");
    Check(parsed.root.Find("bypass") && parsed.root.Find("bypass")->AsBool() == false, "Bool false round-trip");
    Check(parsed.root.Find("empty") && parsed.root.Find("empty")->IsNull(), "Null round-trip");
    Check(parsed.root.Find("gain") && std::abs(parsed.root.Find("gain")->AsNumber() - (-12.5)) < 1e-4, "Float round-trip");
    Check(parsed.root.Find("count") && parsed.root.Find("count")->AsInt() == 42, "Int round-trip");
}

void TestSurrogateEscapeAndBom() {
    const std::string input = "\xEF\xBB\xBF{\"emoji\":\"\\uD83C\\uDFA4\",\"plain\":\"\\u0041\"}";
    const auto parsed = Parse(input);
    Check(parsed.ok, "UTF-8 BOM and surrogate pair JSON should parse");
    Check(parsed.root.Find("plain") && parsed.root.Find("plain")->AsString() == "A", "\\u0041 should decode to A");
    Check(parsed.root.Find("emoji") && parsed.root.Find("emoji")->AsString().size() == 4, "Surrogate pair should decode to 4-byte UTF-8");
}

void TestMalformedAndDepthLimit() {
    Check(!Parse("").ok, "Empty input must fail");
    Check(!Parse("{bad}").ok, "Unquoted key must fail");
    Check(!Parse("{\"a\":01}").ok, "Leading zero number must fail");
    Check(!Parse("{\"a\":1,}").ok, "Trailing comma must fail");
    Check(!Parse("{\"a\":1} extra").ok, "Trailing tokens must fail");
    Check(!Parse("{\"a\":\"\\uD800\"}").ok, "Unpaired surrogate must fail");

    std::string deep;
    for (int i = 0; i < 64; ++i) deep.push_back('[');
    for (int i = 0; i < 64; ++i) deep.push_back(']');
    Check(!Parse(deep, 16).ok, "Excessive nesting depth must fail safely");
}

void TestLocaleIndependence() {
    // Qt / Windows hosts running under European locales often set LC_NUMERIC to comma decimals.
    const char* candidates[] = { "de-DE", "de_DE.UTF-8", "German_Germany.1252", "fr-FR" };
    for (const char* loc : candidates) {
        if (std::setlocale(LC_NUMERIC, loc) != nullptr) {
            break;
        }
    }

    Value obj = Value::MakeObject();
    obj.Set("gain", -12.5);
    obj.Set("ratio", 3.25);
    const std::string jsonText = Stringify(obj, 0);
    Check(jsonText.find("-12.5") != std::string::npos, "JSON serializer must always emit '.' decimal separator");
    Check(jsonText.find("-12,5") == std::string::npos, "JSON serializer must never emit locale ',' decimal separator");

    const auto parsed = Parse("{\"gain\":-12.5,\"tiny\":1.25e-3}");
    Check(parsed.ok, "JSON parser must accept '.' decimals under comma LC_NUMERIC locale");
    Check(parsed.root.Find("gain") && std::abs(parsed.root.Find("gain")->AsNumber() - (-12.5)) < 1.0e-6,
          "Parsed float value must match under comma locale");
    Check(parsed.root.Find("tiny") && std::abs(parsed.root.Find("tiny")->AsNumber() - 0.00125) < 1.0e-8,
          "Parsed scientific float must match under comma locale");

    std::setlocale(LC_NUMERIC, "C");
}

} // namespace

int main() {
    TestRoundTripUtf8AndTypes();
    TestSurrogateEscapeAndBom();
    TestMalformedAndDepthLimit();
    TestLocaleIndependence();

    if (g_failures == 0) {
        std::printf("ALL MINIJSON TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d MINIJSON TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
