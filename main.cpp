// ============================================================
// Duplicate File Detection System  (DSA Project 15)
// Complete program: three approaches, datasets, correctness tests,
// benchmarking (median of 5 runs), CSV output and weighted decision matrix
//
// Rule used by ALL approaches:
//   Record i is a DUPLICATE if an EARLIER record has the SAME CONTENT.
//   Matching fingerprints are only candidates; content is verified.
// ============================================================
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <random>
#include <chrono>
#include <fstream>
#include <iomanip>
using namespace std;

// ------------------------------------------------------------
// 1. Data structures
// ------------------------------------------------------------

// One record: the real content and the fingerprint calculated from it
struct Record {
    string content;
    unsigned long long fingerprint;
};

// Used only by Sort-and-Scan: remembers the original position after sorting
struct SortItem {
    unsigned long long fingerprint;
    int originalIndex;
};

// What every approach returns, so results are easy to compare
struct DetectionResult {
    vector<int> duplicates;              // indexes of duplicate records (ascending)
    long long fingerprintComparisons = 0; // operation count (fingerprints compared / looked up)
    long long contentComparisons = 0;     // how many times real strings were compared
    long long auxSpaceBytes = 0;          // estimated extra memory (not counting the output list)
};

// ------------------------------------------------------------
// 2. Fingerprint generation (deterministic polynomial hash)
// ------------------------------------------------------------
// Same text -> same number, every time.
// unsigned long long wraps around on overflow, so it never crashes.
unsigned long long makeFingerprint(const string& text) {
    unsigned long long fp = 0;
    for (char c : text) {
        fp = fp * 31 + (unsigned char)c;
    }
    return fp;
}

// Builds a record and calculates its fingerprint in one step
Record makeRecord(const string& text) {
    Record r;
    r.content = text;
    r.fingerprint = makeFingerprint(text);
    return r;
}

// ------------------------------------------------------------
// 3. Dataset generators (fixed seed -> repeatable experiments)
// ------------------------------------------------------------
const unsigned int SEED = 12345;

// Random values from a large range: very few duplicates
vector<Record> generateRandom(int n) {
    mt19937 gen(SEED);
    uniform_int_distribution<int> dist(0, n * 20);
    vector<Record> data;
    for (int i = 0; i < n; i++) {
        data.push_back(makeRecord("file_" + to_string(dist(gen))));
    }
    return data;
}

// Needed for comparing records by fingerprint when ordering datasets
bool recordLess(const Record& a, const Record& b) {
    return a.fingerprint < b.fingerprint;
}
bool recordGreater(const Record& a, const Record& b) {
    return a.fingerprint > b.fingerprint;
}

// Random data ordered by ascending fingerprint
vector<Record> generateSorted(int n) {
    vector<Record> data = generateRandom(n);
    stable_sort(data.begin(), data.end(), recordLess);
    return data;
}

// Random data ordered by descending fingerprint
vector<Record> generateReverseSorted(int n) {
    vector<Record> data = generateRandom(n);
    stable_sort(data.begin(), data.end(), recordGreater);
    return data;
}

// Only 5 distinct values, each repeated in one long block
vector<Record> generateRepeated(int n) {
    vector<Record> data;
    int blockSize = max(1, n / 5);
    for (int i = 0; i < n; i++) {
        int value = min(i / blockSize, 4);
        data.push_back(makeRecord("file_" + to_string(value)));
    }
    return data;
}

// Small pool of values (n/10 distinct), so about 90% of records are duplicates
vector<Record> generateManyDuplicates(int n) {
    mt19937 gen(SEED);
    int poolSize = max(1, n / 10);
    uniform_int_distribution<int> dist(0, poolSize - 1);
    vector<Record> data;
    for (int i = 0; i < n; i++) {
        data.push_back(makeRecord("file_" + to_string(dist(gen))));
    }
    return data;
}

// Chooses the generator by pattern name
vector<Record> makeDataset(const string& pattern, int n) {
    if (pattern == "Random")         return generateRandom(n);
    if (pattern == "Sorted")         return generateSorted(n);
    if (pattern == "ReverseSorted")  return generateReverseSorted(n);
    if (pattern == "Repeated")       return generateRepeated(n);
    if (pattern == "ManyDuplicates") return generateManyDuplicates(n);
    return generateRandom(n);
}

// ------------------------------------------------------------
// 4. Approach 1: Linear Scan
// ------------------------------------------------------------
// For each record, look at ALL earlier records one by one.
// Time: O(n^2) worst case. Extra space: O(1) (besides the output list).
DetectionResult linearScan(const vector<Record>& data) {
    DetectionResult result;
    int n = data.size();

    for (int i = 0; i < n; i++) {
        for (int j = 0; j < i; j++) {
            result.fingerprintComparisons++;
            if (data[j].fingerprint == data[i].fingerprint) {
                // Fingerprints match: this is only a CANDIDATE. Check real content.
                result.contentComparisons++;
                if (data[j].content == data[i].content) {
                    result.duplicates.push_back(i);
                    break; // found an earlier twin, stop searching
                }
            }
        }
    }
    result.auxSpaceBytes = 0; // only a few int variables
    return result;
}

// ------------------------------------------------------------
// 5. Approach 2: Sort-and-Scan
// ------------------------------------------------------------
long long sortComparisonCount = 0; // counts comparisons made by sort()

// Order by fingerprint first, then by original index
// (so the earliest record of each group comes first)
bool compareItems(const SortItem& a, const SortItem& b) {
    sortComparisonCount++;
    if (a.fingerprint != b.fingerprint) return a.fingerprint < b.fingerprint;
    return a.originalIndex < b.originalIndex;
}

// Time: O(n log n) for sorting + O(n) for scanning. Extra space: O(n).
DetectionResult sortAndScan(const vector<Record>& data) {
    DetectionResult result;
    int n = data.size();

    // Step 1: make a sorted copy of (fingerprint, original index)
    vector<SortItem> items(n);
    for (int i = 0; i < n; i++) {
        items[i].fingerprint = data[i].fingerprint;
        items[i].originalIndex = i;
    }
    sortComparisonCount = 0;
    sort(items.begin(), items.end(), compareItems);
    result.fingerprintComparisons += sortComparisonCount;

    // Step 2: scan groups of equal fingerprints
    int i = 0;
    while (i < n) {
        // find the end of the group (positions i .. k-1 share a fingerprint)
        int k = i + 1;
        while (k < n) {
            result.fingerprintComparisons++;
            if (items[k].fingerprint != items[i].fingerprint) break;
            k++;
        }

        // inside the group, compare content with the distinct contents seen so far
        // (this handles collisions: equal fingerprint but different content)
        vector<int> uniqueInGroup;
        for (int p = i; p < k; p++) {
            int idx = items[p].originalIndex;
            bool isDuplicate = false;
            for (size_t u = 0; u < uniqueInGroup.size(); u++) {
                result.contentComparisons++;
                if (data[uniqueInGroup[u]].content == data[idx].content) {
                    isDuplicate = true;
                    break;
                }
            }
            if (isDuplicate) result.duplicates.push_back(idx);
            else             uniqueInGroup.push_back(idx);
        }
        i = k;
    }

    // Duplicates were found in fingerprint order; put them in index order
    sort(result.duplicates.begin(), result.duplicates.end());

    // Estimate: the sorted copy of n items (the temporary group list is tiny)
    result.auxSpaceBytes = (long long)n * sizeof(SortItem);
    return result;
}

// ------------------------------------------------------------
// 6. Approach 3: Hash Set (hash-based structure from the STL)
// ------------------------------------------------------------
// We use unordered_map: fingerprint -> indexes of UNIQUE records with that fingerprint.
// A plain set of fingerprints could not tell a collision from a true duplicate.
// Time: O(n) average. Extra space: O(n).
DetectionResult hashSetDetect(const vector<Record>& data) {
    DetectionResult result;
    int n = data.size();
    unordered_map<unsigned long long, vector<int> > seen;

    for (int i = 0; i < n; i++) {
        result.fingerprintComparisons++; // one hash lookup per record
        unordered_map<unsigned long long, vector<int> >::iterator it =
            seen.find(data[i].fingerprint);

        if (it == seen.end()) {
            // fingerprint never seen: definitely a new record
            seen[data[i].fingerprint].push_back(i);
        } else {
            // fingerprint seen before: verify real content
            bool isDuplicate = false;
            vector<int>& uniques = it->second;
            for (size_t u = 0; u < uniques.size(); u++) {
                result.contentComparisons++;
                if (data[uniques[u]].content == data[i].content) {
                    isDuplicate = true;
                    break;
                }
            }
            if (isDuplicate) result.duplicates.push_back(i);
            else             uniques.push_back(i); // a collision: new content, same fingerprint
        }
    }

    // Rough estimate per unique fingerprint:
    //   key (8) + vector object (24) + node pointer (8) + bucket pointer (8) + one stored index (4)
    long long perEntry = sizeof(unsigned long long) + sizeof(vector<int>) + 8 + 8 + sizeof(int);
    result.auxSpaceBytes = (long long)seen.size() * perEntry;
    return result;
}

// ------------------------------------------------------------
// 7. Correctness checking
// ------------------------------------------------------------

// True if both approaches found exactly the same duplicate indexes
bool sameResults(const DetectionResult& a, const DetectionResult& b) {
    return a.duplicates == b.duplicates;
}

// Slow but trusted reference: uses CONTENT only (no fingerprints, no hashing)
vector<int> referenceDuplicates(const vector<Record>& data) {
    vector<int> dups;
    int n = data.size();
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < i; j++) {
            if (data[j].content == data[i].content) {
                dups.push_back(i);
                break;
            }
        }
    }
    return dups;
}

const int REFERENCE_MAX_SIZE = 2000; // reference check is O(n^2), so only for smaller data

// Runs all three approaches on the same data and checks they agree
bool verifyAllApproaches(const vector<Record>& data, const string& label) {
    DetectionResult r1 = linearScan(data);
    DetectionResult r2 = sortAndScan(data);
    DetectionResult r3 = hashSetDetect(data);

    bool ok = sameResults(r1, r2) && sameResults(r1, r3);

    if (ok && (int)data.size() <= REFERENCE_MAX_SIZE) {
        ok = (r1.duplicates == referenceDuplicates(data));
    }

    cout << (ok ? "[PASS] " : "[FAIL] ") << label
         << "  records=" << data.size()
         << "  duplicates: Linear=" << r1.duplicates.size()
         << " Sort=" << r2.duplicates.size()
         << " Hash=" << r3.duplicates.size() << endl;
    return ok;
}

// Prints a list of indexes (used for small examples)
void printIndexes(const vector<int>& v) {
    cout << "{ ";
    for (size_t i = 0; i < v.size(); i++) cout << v[i] << " ";
    cout << "}";
}

// Small example from Stage 2: cat, dog, cat, bird, dog  -> duplicates at 2 and 4
bool runSmallExample() {
    cout << "\n--- Small example (cat, dog, cat, bird, dog) ---" << endl;
    vector<Record> data;
    data.push_back(makeRecord("cat"));
    data.push_back(makeRecord("dog"));
    data.push_back(makeRecord("cat"));
    data.push_back(makeRecord("bird"));
    data.push_back(makeRecord("dog"));

    DetectionResult r1 = linearScan(data);
    DetectionResult r2 = sortAndScan(data);
    DetectionResult r3 = hashSetDetect(data);

    cout << "Linear Scan   : "; printIndexes(r1.duplicates); cout << endl;
    cout << "Sort-and-Scan : "; printIndexes(r2.duplicates); cout << endl;
    cout << "Hash Set      : "; printIndexes(r3.duplicates); cout << endl;

    vector<int> expected;
    expected.push_back(2);
    expected.push_back(4);
    bool ok = (r1.duplicates == expected) && sameResults(r1, r2) && sameResults(r1, r3);
    cout << (ok ? "[PASS]" : "[FAIL]") << " small example" << endl;
    return ok;
}

// Collision test: different contents are given the SAME fingerprint on purpose.
// A correct program must NOT call "xyz" or "def" duplicates of "abc".
bool runCollisionTest() {
    cout << "\n--- Collision test (forced equal fingerprints) ---" << endl;
    string texts[] = {"abc", "xyz", "abc", "xyz", "def", "abc"};
    vector<Record> data;
    for (int i = 0; i < 6; i++) {
        Record r;
        r.content = texts[i];
        r.fingerprint = 55; // forced collision: every record has fingerprint 55
        data.push_back(r);
    }

    DetectionResult r1 = linearScan(data);
    DetectionResult r2 = sortAndScan(data);
    DetectionResult r3 = hashSetDetect(data);

    cout << "Data: abc xyz abc xyz def abc (all fingerprint 55)" << endl;
    cout << "Linear Scan   : "; printIndexes(r1.duplicates); cout << endl;
    cout << "Sort-and-Scan : "; printIndexes(r2.duplicates); cout << endl;
    cout << "Hash Set      : "; printIndexes(r3.duplicates); cout << endl;

    // Real duplicates: index 2 (abc), 3 (xyz), 5 (abc)
    vector<int> expected;
    expected.push_back(2);
    expected.push_back(3);
    expected.push_back(5);
    bool ok = (r1.duplicates == expected) && sameResults(r1, r2) && sameResults(r1, r3);
    cout << (ok ? "[PASS]" : "[FAIL]") << " collision test (expected { 2 3 5 })" << endl;
    return ok;
}

// ------------------------------------------------------------
// 8. Benchmarking
// ------------------------------------------------------------
const int NUMBER_OF_RUNS = 5;               // each experiment is repeated 5 times
const int LINEAR_SCAN_MAX_SIZE = 100000;    // lower this if Linear Scan takes too long on your PC
const char* APPROACH_NAMES[3] = {"Linear Scan", "Sort-and-Scan", "Hash Set"};

// One row of the results table
struct BenchmarkRow {
    string pattern;
    int size;
    string approach;
    double medianTimeMs;          // -1 means "skipped"
    int duplicateCount;
    long long auxSpaceBytes;
    long long fingerprintComparisons;
    long long contentComparisons;
};

// Runs one approach once and returns the time in milliseconds.
// ONLY the algorithm call is between the two timestamps (no console output).
double runOnce(int approachId, const vector<Record>& data, DetectionResult& result) {
    chrono::high_resolution_clock::time_point start = chrono::high_resolution_clock::now();
    if (approachId == 0)      result = linearScan(data);
    else if (approachId == 1) result = sortAndScan(data);
    else                      result = hashSetDetect(data);
    chrono::high_resolution_clock::time_point end = chrono::high_resolution_clock::now();
    chrono::duration<double, milli> elapsed = end - start;
    return elapsed.count();
}

// Median = middle value after sorting the times
double medianOf(vector<double> times) {
    sort(times.begin(), times.end());
    return times[times.size() / 2];
}

// Runs one approach NUMBER_OF_RUNS times and builds a result row
BenchmarkRow benchmarkApproach(int approachId, const string& pattern, const vector<Record>& data) {
    vector<double> times;
    DetectionResult result;
    for (int run = 0; run < NUMBER_OF_RUNS; run++) {
        times.push_back(runOnce(approachId, data, result));
    }
    BenchmarkRow row;
    row.pattern = pattern;
    row.size = data.size();
    row.approach = APPROACH_NAMES[approachId];
    row.medianTimeMs = medianOf(times);
    row.duplicateCount = result.duplicates.size();
    row.auxSpaceBytes = result.auxSpaceBytes;
    row.fingerprintComparisons = result.fingerprintComparisons;
    row.contentComparisons = result.contentComparisons;
    return row;
}

void printTableHeader() {
    cout << left << setw(15) << "Pattern" << setw(9) << "Size" << setw(15) << "Approach"
         << setw(14) << "Median(ms)" << setw(12) << "Duplicates" << setw(14) << "AuxSpace(B)"
         << setw(16) << "FpComparisons" << setw(16) << "ContentComp." << endl;
    cout << string(111, '-') << endl;
}

void printRow(const BenchmarkRow& r) {
    cout << left << setw(15) << r.pattern << setw(9) << r.size << setw(15) << r.approach;
    if (r.medianTimeMs < 0) {
        cout << setw(14) << "skipped" << setw(12) << "-" << setw(14) << "-"
             << setw(16) << "-" << setw(16) << "-" << endl;
    } else {
        cout << setw(14) << fixed << setprecision(3) << r.medianTimeMs
             << setw(12) << r.duplicateCount << setw(14) << r.auxSpaceBytes
             << setw(16) << r.fingerprintComparisons << setw(16) << r.contentComparisons << endl;
    }
}

// One experiment = one pattern + one size. Verifies correctness FIRST, then times.
bool runExperiment(const string& pattern, int size, vector<BenchmarkRow>& rows) {
    vector<Record> data = makeDataset(pattern, size);   // identical data for all 3 approaches

    // Correctness before timing
    if (!verifyAllApproaches(data, pattern)) {
        cout << "Results differ. Benchmark skipped for this dataset." << endl;
        return false;
    }

    for (int a = 0; a < 3; a++) {
        BenchmarkRow row;
        if (a == 0 && size > LINEAR_SCAN_MAX_SIZE) {
            row.pattern = pattern; row.size = size; row.approach = APPROACH_NAMES[a];
            row.medianTimeMs = -1; row.duplicateCount = 0; row.auxSpaceBytes = 0;
            row.fingerprintComparisons = 0; row.contentComparisons = 0;
        } else {
            row = benchmarkApproach(a, pattern, data);
        }
        rows.push_back(row);
        printRow(row);
    }
    return true;
}

// ------------------------------------------------------------
// 9. CSV output (open these files in Excel to draw the graphs)
// ------------------------------------------------------------
const int NUM_SIZES = 4;
const int SIZES[NUM_SIZES] = {100, 1000, 10000, 100000};
const int NUM_PATTERNS = 5;
const char* PATTERNS[NUM_PATTERNS] = {"Random", "Sorted", "ReverseSorted", "Repeated", "ManyDuplicates"};

// Average of time (useSpace=false) or aux space (useSpace=true) over all patterns.
// Returns -1 if any of the rows was skipped.
double averageFor(const vector<BenchmarkRow>& rows, const string& approach, int size, bool useSpace) {
    double total = 0;
    int count = 0;
    for (size_t i = 0; i < rows.size(); i++) {
        if (rows[i].approach == approach && rows[i].size == size) {
            if (rows[i].medianTimeMs < 0) return -1;
            total += useSpace ? (double)rows[i].auxSpaceBytes : rows[i].medianTimeMs;
            count++;
        }
    }
    if (count == 0) return -1;
    return total / count;
}

// Finds one row (used for Graph 2)
const BenchmarkRow* findRow(const vector<BenchmarkRow>& rows, const string& pattern,
                            const string& approach, int size) {
    for (size_t i = 0; i < rows.size(); i++) {
        if (rows[i].pattern == pattern && rows[i].approach == approach && rows[i].size == size)
            return &rows[i];
    }
    return 0;
}

void writeCSVFiles(const vector<BenchmarkRow>& rows) {
    // All raw results
    ofstream all("results.csv");
    all << "Pattern,Size,Approach,MedianTimeMs,Duplicates,AuxSpaceBytes,FingerprintComparisons,ContentComparisons\n";
    for (size_t i = 0; i < rows.size(); i++) {
        const BenchmarkRow& r = rows[i];
        all << r.pattern << "," << r.size << "," << r.approach << "," << fixed << setprecision(4)
            << r.medianTimeMs << "," << r.duplicateCount << "," << r.auxSpaceBytes << ","
            << r.fingerprintComparisons << "," << r.contentComparisons << "\n";
    }
    all.close();

    // Graph 1 and Graph 3: dataset size vs time / space (average over all patterns)
    ofstream g1("graph1_size_vs_time.csv");
    ofstream g3("graph3_size_vs_space.csv");
    g1 << "Size,Linear Scan (ms),Sort-and-Scan (ms),Hash Set (ms)\n";
    g3 << "Size,Linear Scan (bytes),Sort-and-Scan (bytes),Hash Set (bytes)\n";
    for (int s = 0; s < NUM_SIZES; s++) {
        g1 << SIZES[s]; g3 << SIZES[s];
        for (int a = 0; a < 3; a++) {
            double t = averageFor(rows, APPROACH_NAMES[a], SIZES[s], false);
            double sp = averageFor(rows, APPROACH_NAMES[a], SIZES[s], true);
            g1 << "," << fixed << setprecision(4) << t;   // -1 means skipped
            g3 << "," << fixed << setprecision(0) << sp;
        }
        g1 << "\n"; g3 << "\n";
    }
    g1.close(); g3.close();

    // Graph 2: approach comparison at the largest size, one row per pattern
    ofstream g2("graph2_approach_comparison.csv");
    g2 << "Pattern (size " << SIZES[NUM_SIZES - 1] << "),Linear Scan (ms),Sort-and-Scan (ms),Hash Set (ms)\n";
    for (int p = 0; p < NUM_PATTERNS; p++) {
        g2 << PATTERNS[p];
        for (int a = 0; a < 3; a++) {
            const BenchmarkRow* r = findRow(rows, PATTERNS[p], APPROACH_NAMES[a], SIZES[NUM_SIZES - 1]);
            g2 << "," << fixed << setprecision(4) << (r ? r->medianTimeMs : -1);
        }
        g2 << "\n";
    }
    g2.close();

    cout << "\nCSV files written: results.csv, graph1_size_vs_time.csv, "
         << "graph2_approach_comparison.csv, graph3_size_vs_space.csv" << endl;
}

// ------------------------------------------------------------
// 10. Weighted decision matrix (scores come from measured results)
// ------------------------------------------------------------
// Speed score: how many times slower than the fastest approach (5 = best)
int speedScore(double ratioToBest) {
    if (ratioToBest <= 1.5) return 5;
    if (ratioToBest <= 5)   return 4;
    if (ratioToBest <= 20)  return 3;
    if (ratioToBest <= 100) return 2;
    return 1;
}
// Memory score: estimated extra bytes per record
int memoryScore(double bytesPerRecord) {
    if (bytesPerRecord <= 0)  return 5;
    if (bytesPerRecord <= 24) return 4;
    if (bytesPerRecord <= 48) return 3;
    if (bytesPerRecord <= 96) return 2;
    return 1;
}
// Scalability score: how much the time grows when data becomes 10x bigger
// (about 10-13 means almost linear, about 100 means quadratic)
int scalabilityScore(double growth) {
    if (growth <= 15) return 5;
    if (growth <= 30) return 4;
    if (growth <= 60) return 3;
    if (growth <= 90) return 2;
    return 1;
}

void printDecisionMatrix(const vector<BenchmarkRow>& rows) {
    // Use the largest size where all three approaches have results
    int bigIndex = -1;
    for (int s = NUM_SIZES - 1; s >= 1; s--) {
        bool complete = true;
        for (int a = 0; a < 3; a++) {
            if (averageFor(rows, APPROACH_NAMES[a], SIZES[s], false) < 0 ||
                averageFor(rows, APPROACH_NAMES[a], SIZES[s - 1], false) < 0) complete = false;
        }
        if (complete) { bigIndex = s; break; }
    }
    if (bigIndex < 0) {
        cout << "\nDecision matrix needs complete results for two sizes. Run the full benchmark." << endl;
        return;
    }
    int bigSize = SIZES[bigIndex];
    int smallSize = SIZES[bigIndex - 1];

    double times[3], spaces[3], growth[3];
    double bestTime = 1e18;
    for (int a = 0; a < 3; a++) {
        times[a] = averageFor(rows, APPROACH_NAMES[a], bigSize, false);
        spaces[a] = averageFor(rows, APPROACH_NAMES[a], bigSize, true);
        growth[a] = times[a] / averageFor(rows, APPROACH_NAMES[a], smallSize, false);
        if (times[a] < bestTime) bestTime = times[a];
    }

    // Weights (total 100)
    const char* criteria[5] = {"Execution Speed", "Memory Efficiency", "Scalability",
                               "Implementation Simplicity", "Reliability/Correctness"};
    int weights[5] = {30, 15, 25, 10, 20};

    // Scores 1-5 for each approach
    int scores[3][5];
    for (int a = 0; a < 3; a++) {
        scores[a][0] = speedScore(times[a] / bestTime);
        scores[a][1] = memoryScore(spaces[a] / bigSize);
        scores[a][2] = scalabilityScore(growth[a]);
        scores[a][4] = 5; // all three passed every correctness test (collisions handled)
    }
    // Simplicity is a judgement: Linear is easiest, Sort needs index tracking and group checks
    scores[0][3] = 5; scores[1][3] = 3; scores[2][3] = 4;

    cout << "\n=== Weighted Decision Matrix (based on results at size " << bigSize << ") ===" << endl;
    cout << left << setw(28) << "Criterion" << setw(9) << "Weight"
         << setw(14) << "Linear" << setw(16) << "Sort-and-Scan" << setw(10) << "Hash Set" << endl;
    cout << string(77, '-') << endl;
    double totals[3] = {0, 0, 0};
    for (int c = 0; c < 5; c++) {
        cout << left << setw(28) << criteria[c] << setw(9) << (to_string(weights[c]) + "%");
        for (int a = 0; a < 3; a++) {
            cout << setw(a == 1 ? 16 : (a == 0 ? 14 : 10)) << scores[a][c];
            totals[a] += scores[a][c] * weights[c] / 100.0;
        }
        cout << endl;
    }
    cout << string(77, '-') << endl;
    cout << left << setw(37) << "Weighted score (out of 5)";
    for (int a = 0; a < 3; a++) {
        cout << setw(a == 1 ? 16 : (a == 0 ? 14 : 10)) << fixed << setprecision(2) << totals[a];
    }
    cout << endl;

    int best = 0;
    for (int a = 1; a < 3; a++) if (totals[a] > totals[best]) best = a;
    cout << "\nRecommended approach: " << APPROACH_NAMES[best] << endl;
    cout << "Measured at size " << bigSize << " (average over all patterns):" << endl;
    for (int a = 0; a < 3; a++) {
        cout << "  " << left << setw(15) << APPROACH_NAMES[a] << fixed << setprecision(3)
             << setw(12) << times[a] << "ms   " << setw(10) << setprecision(0) << spaces[a]
             << " bytes   growth " << setprecision(1) << growth[a] << "x for 10x more data" << endl;
    }
}

// ------------------------------------------------------------
// 11. Menu options
// ------------------------------------------------------------
void runCorrectnessTests() {
    bool allOk = true;
    allOk = runSmallExample() && allOk;
    allOk = runCollisionTest() && allOk;

    cout << "\n--- Generated datasets ---" << endl;
    int testSizes[] = {100, 1000, 10000};
    for (int s = 0; s < 3; s++) {
        for (int p = 0; p < NUM_PATTERNS; p++) {
            vector<Record> data = makeDataset(PATTERNS[p], testSizes[s]);
            allOk = verifyAllApproaches(data, PATTERNS[p]) && allOk;
        }
    }
    cout << "\n" << (allOk ? "ALL TESTS PASSED" : "SOME TESTS FAILED") << endl;
}

void runSingleExperiment() {
    cout << "Patterns: 1 Random, 2 Sorted, 3 ReverseSorted, 4 Repeated, 5 ManyDuplicates" << endl;
    cout << "Choose pattern (1-5): ";
    int p;
    cin >> p;
    cout << "Number of records: ";
    int n;
    cin >> n;
    if (!cin || p < 1 || p > 5 || n < 1) {
        cin.clear();
        cin.ignore(1000, '\n');
        cout << "Invalid input." << endl;
        return;
    }
    vector<BenchmarkRow> rows;
    printTableHeader();
    runExperiment(PATTERNS[p - 1], n, rows);
}

void runFullBenchmark() {
    vector<BenchmarkRow> rows;
    cout << "\nRunning full benchmark (each result = median of " << NUMBER_OF_RUNS << " runs)..." << endl;
    cout << "The 100000-record Linear Scan can take a while, please wait.\n" << endl;
    printTableHeader();
    for (int s = 0; s < NUM_SIZES; s++) {
        for (int p = 0; p < NUM_PATTERNS; p++) {
            runExperiment(PATTERNS[p], SIZES[s], rows);
        }
    }
    writeCSVFiles(rows);
    printDecisionMatrix(rows);
}

// ------------------------------------------------------------
// 12. main(): simple console menu
// ------------------------------------------------------------
int main() {
    cout << "=== Duplicate File Detection System (DSA Project 15) ===" << endl;
    int choice = 0;
    while (choice != 4) {
        cout << "\n1. Run correctness tests" << endl;
        cout << "2. Run a single experiment" << endl;
        cout << "3. Run full benchmark (saves CSV files, prints decision matrix)" << endl;
        cout << "4. Exit" << endl;
        cout << "Enter choice: ";
        if (!(cin >> choice)) break;
        if (choice == 1)      runCorrectnessTests();
        else if (choice == 2) runSingleExperiment();
        else if (choice == 3) runFullBenchmark();
        else if (choice != 4) cout << "Invalid choice." << endl;
    }
    cout << "Goodbye." << endl;
    return 0;
}
