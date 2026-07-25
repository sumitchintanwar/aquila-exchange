import subprocess
import os
import glob

def run():
    print("Starting Comprehensive Regression Suite...")
    
    test_files = glob.glob("core/test_*.cpp")
    fuzz_files = glob.glob("core/fuzz_*.cpp")
    bench_simulator = glob.glob("core/bench_simulator.cpp")
    bench_validator = glob.glob("core/bench_validator.cpp")
    
    ALL_TESTS = test_files + fuzz_files + bench_simulator + bench_validator
    
    results = {}
    
    for cpp_file in ALL_TESTS:
        name = os.path.basename(cpp_file).replace('.cpp', '')
        exe = f"{name}.exe"
        
        print(f"Compiling {name}...")
        compile_cmd = ["g++", "-O3", "-std=c++20", "-march=native", "-Icore", cpp_file, "-o", exe]
        
        # Link Winsock for networking tests on Windows
        if "tcp" in name or "session" in name or "framer" in name or "soupbintcp" in name or "publisher" in name:
            compile_cmd.append("-lws2_32")
            
        c_res = subprocess.run(compile_cmd, capture_output=True, text=True)
        
        if c_res.returncode != 0:
            results[name] = {"status": "COMPILE_ERROR", "log": c_res.stderr}
            print(f"Compile failed for {name}")
            continue
            
        print(f"Running {name}...")
        if name == "test_crash_recovery":
            # Just test parent
            r_res = subprocess.run([f".\\{exe}"], capture_output=True, text=True)
        elif name.startswith("fuzz_"):
            # They have standard main now, just run them
            r_res = subprocess.run([f".\\{exe}"], capture_output=True, text=True)
        else:
            r_res = subprocess.run([f".\\{exe}"], capture_output=True, text=True)
            
        if r_res.returncode != 0:
            results[name] = {"status": "FAIL", "log": r_res.stdout + "\n" + r_res.stderr}
            print(f"Test failed for {name}")
        else:
            results[name] = {"status": "PASS", "log": r_res.stdout}
            print(f"Test passed for {name}")
            
    with open("regression_results.txt", "w") as f:
        for t, res in results.items():
            f.write(f"=== {t} : {res['status']} ===\n")
            f.write(res['log'])
            f.write("\n\n")
            
    print("Regression suite complete. Results in regression_results.txt")

if __name__ == "__main__":
    run()
