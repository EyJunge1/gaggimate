#include "display/models/profile.h"
#include <cstdio>

int main() {
    std::string input;
    int c;
    while ((c = getchar()) != EOF)
        input.push_back(static_cast<char>(c));
    JsonDocument doc;
    Profile profile;
    if (deserializeJson(doc, input.c_str()) || !parseProfile(doc.as<JsonObject>(), profile))
        return 1;
    JsonDocument output;
    auto root = output.to<JsonObject>();
    writeProfile(root, profile);
    String serialized;
    serializeJson(output, serialized);
    puts(serialized.c_str());
    return output.overflowed();
}
