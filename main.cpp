#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

namespace {

const string DB_FILE = "data.db";

struct Entry {
    string key;
    string value;
    long long expiresAt = 0; // 0 means no expiration
    bool deleted = false;
};

struct HashField {
    string hash;
    string field;
    string value;
    bool deleted = false;
};

struct ListEntry {
    string key;
    vector<string> values;
    bool deleted = false;
};

struct Operation {
    string name;
    vector<string> args;
};

vector<Entry> database;
vector<HashField> hashes;
vector<ListEntry> lists;
vector<Operation> transactionLog;
bool transactionActive = false;

long long nowSeconds() {
    return chrono::duration_cast<chrono::seconds>(
        chrono::system_clock::now().time_since_epoch()).count();
}

string encode(const string& input) {
    static const char digits[] = "0123456789ABCDEF";
    string output;
    output.reserve(input.size() * 2);
    for (unsigned char ch : input) {
        output.push_back(digits[ch >> 4]);
        output.push_back(digits[ch & 0x0F]);
    }
    return output;
}

bool decode(const string& input, string& output) {
    if (input.size() % 2 != 0) return false;
    output.clear();
    for (size_t i = 0; i < input.size(); i += 2) {
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        int high = nibble(input[i]);
        int low = nibble(input[i + 1]);
        if (high < 0 || low < 0) return false;
        output.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

int findEntry(const string& key) {
    for (size_t i = 0; i < database.size(); ++i) {
        if (database[i].key == key && !database[i].deleted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool isExpired(const Entry& entry) {
    return entry.expiresAt != 0 && entry.expiresAt <= nowSeconds();
}

int findHashField(const string& hash, const string& field) {
    for (size_t i = 0; i < hashes.size(); ++i) {
        if (hashes[i].hash == hash && hashes[i].field == field &&
            !hashes[i].deleted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int findList(const string& key) {
    for (size_t i = 0; i < lists.size(); ++i) {
        if (lists[i].key == key && !lists[i].deleted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void applyOperation(const Operation& op);

bool appendOperations(const vector<Operation>& operations) {
    ofstream file(DB_FILE, ios::app);
    if (!file.is_open()) return false;

    for (const Operation& op : operations) {
        file << op.name;
        for (const string& arg : op.args) file << ' ' << encode(arg);
        file << '\n';
    }
    file.flush();
    return file.good();
}

bool persistAndApply(const Operation& op) {
    if (transactionActive) {
        applyOperation(op);
        transactionLog.push_back(op);
        return true;
    }
    if (!appendOperations(vector<Operation>{op})) return false;
    applyOperation(op);
    return true;
}

void applyOperation(const Operation& op) {
    const vector<string>& a = op.args;

    if (op.name == "SET" && a.size() == 2) {
        int index = findEntry(a[0]);
        if (index < 0) database.push_back({a[0], a[1], 0, false});
        else {
            database[index].value = a[1];
            database[index].expiresAt = 0;
        }
    } else if (op.name == "DEL" && a.size() == 1) {
        int index = findEntry(a[0]);
        if (index >= 0) database[index].deleted = true;
        int listIndex = findList(a[0]);
        if (listIndex >= 0) lists[listIndex].deleted = true;
        for (HashField& field : hashes) {
            if (field.hash == a[0]) field.deleted = true;
        }
    } else if (op.name == "EXPIRE" && a.size() == 2) {
        int index = findEntry(a[0]);
        if (index >= 0) database[index].expiresAt = stoll(a[1]);
    } else if (op.name == "FLUSH") {
        for (Entry& entry : database) entry.deleted = true;
        for (HashField& field : hashes) field.deleted = true;
        for (ListEntry& list : lists) list.deleted = true;
    } else if (op.name == "HSET" && a.size() == 3) {
        int index = findHashField(a[0], a[1]);
        if (index < 0) hashes.push_back({a[0], a[1], a[2], false});
        else hashes[index].value = a[2];
    } else if (op.name == "LPUSH" && a.size() == 2) {
        int index = findList(a[0]);
        if (index < 0) {
            lists.push_back({a[0], {a[1]}, false});
        } else {
            lists[index].values.insert(lists[index].values.begin(), a[1]);
        }
    } else if (op.name == "RPUSH" && a.size() == 2) {
        int index = findList(a[0]);
        if (index < 0) lists.push_back({a[0], {a[1]}, false});
        else lists[index].values.push_back(a[1]);
    }
}

bool parseInteger(const string& text, long long& value) {
    if (text.empty()) return false;
    try {
        size_t used = 0;
        value = stoll(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

void loadDatabase() {
    ifstream file(DB_FILE);
    string line;
    while (getline(file, line)) {
        istringstream stream(line);
        string name, encoded;
        Operation op;
        if (!(stream >> name)) continue;
        op.name = name;
        bool valid = true;
        while (stream >> encoded) {
            string decoded;
            if (!decode(encoded, decoded)) {
                valid = false;
                break;
            }
            op.args.push_back(decoded);
        }
        if (valid) {
            try {
                applyOperation(op);
            } catch (...) {
                // Ignore a malformed or incomplete log record.
            }
        }
    }
}

void printValue(const string& value) {
    cout << value << '\n';
}

void executeCommand(const string& line, bool& shouldExit) {
    istringstream input(line);
    string command;
    if (!(input >> command)) return;

    if (command == "SET") {
        string key, value;
        if (!(input >> key)) { printValue("ERROR"); return; }
        getline(input >> ws, value);
        if (value.empty()) { printValue("ERROR"); return; }
        if (!persistAndApply({"SET", {key, value}})) printValue("ERROR");
        else printValue("OK");
    } else if (command == "GET") {
        string key;
        if (!(input >> key)) { printValue("ERROR"); return; }
        int index = findEntry(key);
        if (index < 0 || isExpired(database[index])) printValue("(nil)");
        else printValue(database[index].value);
    } else if (command == "DEL") {
        string key;
        if (!(input >> key)) { printValue("ERROR"); return; }
        int index = findEntry(key);
        int listIndex = findList(key);
        bool exists = (index >= 0 && !isExpired(database[index])) || listIndex >= 0;
        for (const HashField& field : hashes) {
            if (field.hash == key && !field.deleted) exists = true;
        }
        if (!exists) { printValue("0"); return; }
        if (!persistAndApply({"DEL", {key}})) printValue("ERROR");
        else printValue("1");
    } else if (command == "EXISTS") {
        string key;
        if (!(input >> key)) { printValue("ERROR"); return; }
        int index = findEntry(key);
        bool exists = index >= 0 && !isExpired(database[index]);
        if (findList(key) >= 0) exists = true;
        for (const HashField& field : hashes) {
            if (field.hash == key && !field.deleted) exists = true;
        }
        printValue(exists ? "1" : "0");
    } else if (command == "MSET") {
        vector<string> args;
        string token;
        while (input >> token) args.push_back(token);
        if (args.empty() || args.size() % 2 != 0) { printValue("ERROR"); return; }
        vector<Operation> ops;
        for (size_t i = 0; i < args.size(); i += 2)
            ops.push_back({"SET", {args[i], args[i + 1]}});
        if (transactionActive) {
            for (const Operation& op : ops) {
                applyOperation(op);
                transactionLog.push_back(op);
            }
        } else if (!appendOperations(ops)) {
            printValue("ERROR"); return;
        } else {
            for (const Operation& op : ops) applyOperation(op);
        }
        printValue("OK");
    } else if (command == "MGET") {
        string key;
        bool any = false;
        while (input >> key) {
            any = true;
            int index = findEntry(key);
            if (index < 0 || isExpired(database[index])) printValue("(nil)");
            else printValue(database[index].value);
        }
        if (!any) printValue("ERROR");
    } else if (command == "EXPIRE") {
        string key, secondsText;
        long long seconds;
        if (!(input >> key >> secondsText) || !parseInteger(secondsText, seconds)) {
            printValue("ERROR"); return;
        }
        int index = findEntry(key);
        if (index < 0 || isExpired(database[index])) { printValue("0"); return; }
        long long expiry = seconds <= 0 ? nowSeconds() : nowSeconds() + seconds;
        if (!persistAndApply({"EXPIRE", {key, to_string(expiry)}})) printValue("ERROR");
        else printValue("1");
    } else if (command == "TTL") {
        string key;
        if (!(input >> key)) { printValue("ERROR"); return; }
        int index = findEntry(key);
        if (index < 0 || isExpired(database[index])) printValue("-2");
        else if (database[index].expiresAt == 0) printValue("-1");
        else printValue(to_string(max(0LL, database[index].expiresAt - nowSeconds())));
    } else if (command == "RANGE") {
        string start, end;
        if (!(input >> start >> end) || start > end) { printValue("ERROR"); return; }
        vector<Entry> matches;
        for (const Entry& entry : database) {
            if (!entry.deleted && !isExpired(entry) &&
                entry.key >= start && entry.key <= end) matches.push_back(entry);
        }
        sort(matches.begin(), matches.end(),
             [](const Entry& lhs, const Entry& rhs) { return lhs.key < rhs.key; });
        for (const Entry& entry : matches) cout << entry.key << ' ' << entry.value << '\n';
    } else if (command == "BEGIN") {
        if (transactionActive) { printValue("ERROR"); return; }
        transactionActive = true;
        transactionLog.clear();
        printValue("OK");
    } else if (command == "COMMIT") {
        if (!transactionActive) { printValue("ERROR"); return; }
        bool success = appendOperations(transactionLog);
        if (!success) {
            printValue("ERROR");
            return;
        }
        transactionLog.clear();
        transactionActive = false;
        printValue("OK");
    } else if (command == "ABORT") {
        if (!transactionActive) { printValue("ERROR"); return; }
        // Rebuild from disk to discard the uncommitted in-memory changes.
        database.clear();
        hashes.clear();
        lists.clear();
        transactionLog.clear();
        transactionActive = false;
        loadDatabase();
        printValue("OK");
    } else if (command == "HSET") {
        string hash, field, value;
        if (!(input >> hash >> field)) { printValue("ERROR"); return; }
        getline(input >> ws, value);
        if (value.empty()) { printValue("ERROR"); return; }
        if (!persistAndApply({"HSET", {hash, field, value}})) printValue("ERROR");
        else printValue("OK");
    } else if (command == "HGET") {
        string hash, field;
        if (!(input >> hash >> field)) { printValue("ERROR"); return; }
        int index = findHashField(hash, field);
        if (index < 0) printValue("(nil)");
        else printValue(hashes[index].value);
    } else if (command == "HGETALL") {
        string hash;
        if (!(input >> hash)) { printValue("ERROR"); return; }
        vector<HashField> fields;
        for (const HashField& field : hashes)
            if (field.hash == hash && !field.deleted) fields.push_back(field);
        sort(fields.begin(), fields.end(),
             [](const HashField& a, const HashField& b) { return a.field < b.field; });
        for (const HashField& field : fields)
            cout << field.field << ' ' << field.value << '\n';
    } else if (command == "LPUSH" || command == "RPUSH") {
        string key, value;
        if (!(input >> key)) { printValue("ERROR"); return; }
        getline(input >> ws, value);
        if (value.empty()) { printValue("ERROR"); return; }
        if (!persistAndApply({command, {key, value}})) printValue("ERROR");
        else {
            int index = findList(key);
            printValue(index < 0 ? "0" : to_string(lists[index].values.size()));
        }
    } else if (command == "LRANGE") {
        string key, startText, stopText;
        long long start, stop;
        if (!(input >> key >> startText >> stopText) ||
            !parseInteger(startText, start) || !parseInteger(stopText, stop)) {
            printValue("ERROR"); return;
        }
        int index = findList(key);
        if (index < 0) return;
        const vector<string>& values = lists[index].values;
        long long size = static_cast<long long>(values.size());
        if (start < 0) start += size;
        if (stop < 0) stop += size;
        start = max(0LL, start);
        stop = min(size - 1, stop);
        for (long long i = start; i <= stop && i < size; ++i)
            printValue(values[static_cast<size_t>(i)]);
    } else if (command == "INCR" || command == "DECR") {
        string key;
        if (!(input >> key)) { printValue("ERROR"); return; }
        int index = findEntry(key);
        long long current = 0;
        if (index >= 0 && !isExpired(database[index]) &&
            !parseInteger(database[index].value, current)) {
            printValue("ERROR"); return;
        }
        if (command == "INCR" && current == numeric_limits<long long>::max()) {
            printValue("ERROR"); return;
        }
        if (command == "DECR" && current == numeric_limits<long long>::min()) {
            printValue("ERROR"); return;
        }
        long long next = current + (command == "INCR" ? 1 : -1);
        if (!persistAndApply({"SET", {key, to_string(next)}})) printValue("ERROR");
        else printValue(to_string(next));
    } else if (command == "FLUSHDB") {
        if (!persistAndApply({"FLUSH", {}})) printValue("ERROR");
        else printValue("OK");
    } else if (command == "EXIT") {
        if (transactionActive) {
            // An uncommitted transaction is discarded on graceful exit.
            database.clear();
            hashes.clear();
            lists.clear();
            transactionLog.clear();
            transactionActive = false;
            loadDatabase();
        }
        shouldExit = true;
    } else {
        printValue("ERROR");
    }
}

} // namespace

int main() {
    loadDatabase();
    string line;
    bool shouldExit = false;
    while (!shouldExit && getline(cin, line)) {
        executeCommand(line, shouldExit);
    }
    return 0;
}
