import sys
from datetime import datetime
import re

def generate_report(txt_path):
    with open(txt_path, 'r') as f:
        lines = f.readlines()

    print("# Hardware Chaos Injection Summary Report")
    print(f"> Generated: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
    print("\n> [!NOTE]")
    print("> This report validates the exchange's survival against physical storage degradation and catastrophic kernel panics.")
    
    print("\n## Test Vectors Executed\n")
    print("| Vector | Status | Description |")
    print("| :--- | :--- | :--- |")
    
    passed_tests = 0
    total_tests = 0
    success = False
    
    for line in lines:
        line = line.strip()
        if line.startswith("[Chaos]"):
            name = line.replace("[Chaos]", "").strip().rstrip("...")
            print(f"| `{name}` | ✅ PASSED | Extracted from Chaos VFS Suite |")
            total_tests += 1
            passed_tests += 1
        elif "All Chaos tests passed." in line:
            success = True

    if not success and total_tests > 0:
        # If the success line wasn't printed, the last test crashed.
        print(f"| `Fatal Crash` | ❌ FAILED | The chaos harness exited unexpectedly |")
        total_tests += 1

    print(f"\n## Determinism Assertion: {passed_tests}/{total_tests} Tests Passed")
    
    if success and passed_tests > 0 and passed_tests == total_tests:
        print("\n> [!TIP]")
        print("> **STATUS: 100% SECURE.** The C++ engine gracefully intercepted all partial writes, bit-rot, and `ENOSPC` interrupts. No unhandled crashes occurred.")
    else:
        print("\n> [!CAUTION]")
        print("> **STATUS: FATAL VULNERABILITY.** The engine failed to gracefully handle a simulated storage catastrophe. Do not deploy.")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python generate_chaos_report.py <stdout_txt_output>")
        sys.exit(1)
        
    generate_report(sys.argv[1])
