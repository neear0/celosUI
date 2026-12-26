#include "paths.h"
#include <fstream>

bool celosia::read_file(std::string_view path, std::string* contents) {
    contents->clear();
    std::ifstream file(path_of(path), std::ios::binary);
    char part[4096];
    while (file.read(part, sizeof(part)), file.gcount() > 0)
        contents->append(part, (size_t)file.gcount());
    return file.eof() && !file.bad(); // a folder can be opened, but not read
}
