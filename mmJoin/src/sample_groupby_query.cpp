#include <iostream>
#include <fstream>
#include <string>
#include <chrono>
#include <memory>

#include "tclap-1.2.1/include/tclap/CmdLine.h"

#include "database/Int64CSVTable.h"
#include "database/jefastBuilder.h"
#include "database/jefastIndex.h"

double experiment_timeout = 3600.0 * 24;

struct settings_t {
    std::string data_path;
};

settings_t settings;

void parse_settings(int argc, char *argv[]) {
    TCLAP::CmdLine cmd("Sample Group-by queries on test_groupby data.", ' ');

    TCLAP::ValueArg<std::string> arg_data_path(
        "D", // flag
        "data_path", // name
        "the path to the directory that contains the test_groupby data. "
        "If empty, it defaults to ./test_groupby/", // desc
        false,
        "",
        "string",
        cmd);

    cmd.parse(argc, argv);

    settings.data_path = arg_data_path.getValue();

    if (settings.data_path.empty()) {
        settings.data_path = std::string("./test_groupby/");
    } else {
        if (!settings.data_path[settings.data_path.length() - 1] == '/') {
            settings.data_path.push_back('/');
        }
    }
}

/*
 * {}_{t1.col0}\gamma t1 \bowtie_{t1.col1 = t2.col0} t2
 */
bool run_test_groupby() {
    std::cout << std::endl << "run_test_groupby()" << std::endl;
    std::cout << "loading data..." << std::endl;

    auto t1 = std::make_shared<Int64CSVTable>();
    if (!t1->load(settings.data_path + "t1.csv", {0, 1}, ',')) {
        return false;
    }

    auto t2 = std::make_shared<Int64CSVTable>();
    if (!t2->load(settings.data_path + "t2.csv", {0, 1}, ',')) {
        return false;
    }

    std::cout << "loading finished" << std::endl << std::endl;
    std::cout << "Table sizes:" << std::endl;
    std::cout << "t1 = " << t1->row_count() << std::endl;
    std::cout << "t2 = " << t2->row_count() << std::endl;

    std::cout << std::endl << "DP..." << std::endl;
    auto build_t1 = std::chrono::steady_clock::now();
    
    JefastBuilder builder;
    int t1no = builder.AddTableToFork(t1, -1, -1, -1);
    int t2no = builder.AddTableToFork(t2,
        /*thisTableJoinColIndex=*/0,  // t2.col0
        /*prevTableJoinColIndex=*/1,  // t1.col1
        /*prevTableNumber=*/t1no);
    builder.GroupingAtStarting(0); // group-by t1.col0
    auto index = builder.BuildFork();
    auto build_t2 = std::chrono::steady_clock::now();
    
    // reserving space in results is not strictly necessary
    // GetRandomJoin will automatically resize results on entry
    std::vector<jefastKey_t> all_results;
    all_results.reserve(10000000);
    std::vector<jefastKey_t> results(index->GetNumberOfLevels());
    auto group_enumerator = index->GetStartingLHSEnumerator();
    
    // intentionaly to make it large so that we can verify the
    // sample is indeed likely to be uniform within group
    const uint64_t sample_size_per_group = 20;

    auto sample_t1 = std::chrono::steady_clock::now();
    uint64_t count = 0;
    while (group_enumerator->Step()) {
        uint64_t j = 0;
fetch_next:
        if (index->GetRandomJoin(*group_enumerator, results)) {
            all_results.push_back(t1->get_int64(results[t1no], 0));
            all_results.push_back(t1->get_int64(results[t1no], 1));
            all_results.push_back(t2->get_int64(results[t2no], 0));
            all_results.push_back(t2->get_int64(results[t2no], 1));

            ++count;
            if (++j < sample_size_per_group)
                goto fetch_next;
        }
    }
    auto sample_t2 = std::chrono::steady_clock::now();
    std::cout << "Sample size\tBuild time (s)\tSample time (s)"
                << std::endl;
    std::cout << count << '\t'
        << std::chrono::duration_cast<std::chrono::duration<
            double>>(build_t2 - build_t1).count() << '\t'
        << std::chrono::duration_cast<std::chrono::duration<
            double>>(sample_t2 - sample_t1).count() << std::endl;
    
    std::string outfname = settings.data_path + "out.csv";
    std::cout << "writing reuslts to " << outfname << std::endl;
    std::ofstream fout(outfname);
    for (uint64_t i = 0; i < count; ++i) {
        fout << all_results[i * 4] << ','
             << all_results[i * 4 + 1] << ','
             << all_results[i * 4 + 2] << ','
             << all_results[i * 4 + 3] << std::endl;
    }
    fout.close();

    return true;
}

int main(int argc, char *argv[]) {
    parse_settings(argc, argv);
    
    std::cout << "data_path = " << settings.data_path << std::endl;

    if (!run_test_groupby()) {
        std::cout << "[ERROR] something went wrong with test_groupby, "
            "maybe some data file is missing or is mal-formatted"
            << std::endl;
    }

    return 0;
}
