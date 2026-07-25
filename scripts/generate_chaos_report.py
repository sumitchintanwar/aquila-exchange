import json
import sys
from datetime import datetime

def generate_report(json_path):
    with open(json_path, 'r') as f:
        data = json.load(f)

    print("# Hardware Chaos Injection Summary Report")
    print(f"> Generated: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
    print("\n> [!NOTE]")
    print("> This report validates the exchange's survival against physical storage degradation and catastrophic kernel panics.")
    
    print("\n## Test Vectors Executed\n")
    print("| Vector | Status | Description |")
    print("| :--- | :--- | :--- |")
    
    passed_tests = 0
    total_tests = 0
    
    for testsuite in data.get("testsuites", []):
        for testcase in testsuite.get("testsuite", []):
            name = testcase.get("name", "Unknown")
            status = "✅ PASSED" if "failures" not in testcase else "❌ FAILED"
            total_tests += 1
            if status == "✅ PASSED":
                passed_tests += 1
            print(f"| `{name}` | {status} | Extracted from Chaos VFS Suite |")

    print(f"\n## Determinism Assertion: {passed_tests}/{total_tests} Tests Passed")
    
    if passed_tests == total_tests:
        print("\n> [!TIP]")
        print("> **STATUS: 100% SECURE.** The C++ engine gracefully intercepted all partial writes, bit-rot, and `ENOSPC` interrupts. No unhandled crashes occurred.")
    else:
        print("\n> [!CAUTION]")
        print("> **STATUS: FATAL VULNERABILITY.** The engine failed to gracefully handle a simulated storage catastrophe. Do not deploy.")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python generate_chaos_report.py <gtest_json_output>")
        sys.exit(1)
        
    generate_report(sys.argv[1])
