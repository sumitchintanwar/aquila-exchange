import subprocess
import os
import glob

def run():
    print("Starting Comprehensive Regression Suite via CTest...")
    
    # 1. Run standard CTest suite
    print("Running Integration and Unit Tests...")
    c_res = subprocess.run(["ctest", "--output-on-failure", "-j", str(os.cpu_count())], cwd="build", capture_output=True, text=True)
    if c_res.returncode != 0:
        print("CTest suite failed!")
        print(c_res.stdout)
        print(c_res.stderr)
    else:
        print("CTest suite passed successfully.")

    # 2. Run standalone fuzzers briefly for regression check
    fuzzers = ["fuzz_framer", "fuzz_engine"]
    for fz in fuzzers:
        print(f"Running Fuzzer: {fz}...")
        corpus_dir = f"build/fuzz_corpus_{fz}"
        os.makedirs(corpus_dir, exist_ok=True)
        fz_res = subprocess.run([f"./build/tests/{fz}", corpus_dir, "-max_total_time=5"], capture_output=True, text=True)
        if fz_res.returncode != 0:
            print(f"Fuzzer {fz} crashed!")
            print(fz_res.stdout)
        else:
            print(f"Fuzzer {fz} passed basic stability.")

    print("Regression suite complete.")

if __name__ == "__main__":
    run()
