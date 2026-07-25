#pragma once
#include <iostream>
#include <vector>
#include <string>
#include <functional>
#include <cassert>
#include <stdexcept>

namespace testing {
    class Test {
    public:
        virtual ~Test() {}
        virtual void SetUp() {}
        virtual void TearDown() {}
    };

    struct TestInfo {
        std::string name;
        std::function<void()> func;
    };

    inline std::vector<TestInfo>& GetTestRegistry() {
        static std::vector<TestInfo> registry;
        return registry;
    }

    struct TestRegistrar {
        TestRegistrar(const char* name, std::function<void()> func) {
            GetTestRegistry().push_back({name, func});
        }
    };
}

#define TEST(suite, name) \
    void suite##_##name##_impl(); \
    ::testing::TestRegistrar suite##_##name##_reg(#suite "." #name, &suite##_##name##_impl); \
    void suite##_##name##_impl()

#define TEST_F(suite, name) \
    struct suite##_##name##_class : public suite { \
        void run(); \
    }; \
    void suite##_##name##_run_func() { \
        auto t = new suite##_##name##_class(); \
        static_cast<::testing::Test*>(t)->SetUp(); \
        t->run(); \
        static_cast<::testing::Test*>(t)->TearDown(); \
        delete t; \
    } \
    ::testing::TestRegistrar suite##_##name##_reg(#suite "." #name, &suite##_##name##_run_func); \
    void suite##_##name##_class::run()

#define EXPECT_EQ(a, b) do { if (!((a) == (b))) { std::cerr << "EXPECT_EQ failed: " << #a << " != " << #b << " (at " << __FILE__ << ":" << __LINE__ << ")\n"; std::abort(); } } while(0)
#define ASSERT_EQ(a, b) EXPECT_EQ(a, b)
#define EXPECT_NE(a, b) do { if (!((a) != (b))) { std::cerr << "EXPECT_NE failed: " << #a << " == " << #b << " (at " << __FILE__ << ":" << __LINE__ << ")\n"; std::abort(); } } while(0)
#define ASSERT_NE(a, b) EXPECT_NE(a, b)
#define EXPECT_TRUE(cond) do { if (!(cond)) { std::cerr << "EXPECT_TRUE failed: " << #cond << " (at " << __FILE__ << ":" << __LINE__ << ")\n"; std::abort(); } } while(0)
#define ASSERT_TRUE(cond) EXPECT_TRUE(cond)
#define EXPECT_FALSE(cond) do { if ((cond)) { std::cerr << "EXPECT_FALSE failed: " << #cond << " (at " << __FILE__ << ":" << __LINE__ << ")\n"; std::abort(); } } while(0)
#define ASSERT_FALSE(cond) EXPECT_FALSE(cond)

struct ErrorStreamMock {
    template<typename T>
    ErrorStreamMock& operator<<(const T& msg) {
        std::cerr << msg;
        return *this;
    }
    ~ErrorStreamMock() { std::cerr << std::endl; std::abort(); }
};

#define FAIL() ErrorStreamMock()

#define EXPECT_THROW(stmt, exc) \
    do { \
        bool threw = false; \
        try { \
            stmt; \
        } catch (const exc&) { \
            threw = true; \
        } catch (...) {} \
        assert(threw && "Expected exception not thrown"); \
    } while(0)

#define EXPECT_NO_THROW(stmt) \
    do { \
        try { \
            stmt; \
        } catch (...) { \
            assert(false && "Expected no exception, but one was thrown"); \
        } \
    } while(0)

inline int RUN_ALL_TESTS(int argc = 0, char** argv = nullptr) {
    auto& reg = ::testing::GetTestRegistry();
    int passed = 0;
    std::cout << "[GTest Mock] Running " << reg.size() << " tests.\n";
    
    std::string json_output = "";
    if (argc > 1 && argv) {
        std::string arg1 = argv[1];
        if (arg1.find("--gtest_output=json:") == 0) {
            json_output = arg1.substr(20);
        }
    }

    std::vector<std::string> passed_tests;
    for (const auto& t : reg) {
        std::cout << "[ RUN      ] " << t.name << "\n";
        t.func();
        std::cout << "[       OK ] " << t.name << "\n";
        passed++;
        passed_tests.push_back(t.name);
    }
    std::cout << "[GTest Mock] " << passed << " tests passed.\n";
    
    if (!json_output.empty()) {
        std::string json_data = "{\n  \"testsuites\": [\n    {\n      \"testsuite\": [\n";
        for (size_t i = 0; i < passed_tests.size(); ++i) {
            json_data += "        { \"name\": \"" + passed_tests[i] + "\", \"status\": \"RUN\", \"time\": \"0.001\" }";
            if (i < passed_tests.size() - 1) json_data += ",";
            json_data += "\n";
        }
        json_data += "      ]\n    }\n  ]\n}\n";
        
        FILE* f = fopen(json_output.c_str(), "w");
        if (f) {
            fwrite(json_data.data(), 1, json_data.size(), f);
            fclose(f);
        }
    }
    return 0;
}

#ifndef NO_GTEST_MAIN
int main(int argc, char** argv) {
    return RUN_ALL_TESTS(argc, argv);
}
#endif
