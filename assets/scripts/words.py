# makes Thai.words, Lao.words, Khmer.words and Myanmar.words, which say where a line of these scripts can break (see
# ui/resources/words.cpp), out of the word lists of ICU. only needed again when those change:
#   python3 assets/scripts/words.py [a folder with thaidict.txt, laodict.txt, khmerdict.txt and burmesedict.txt]
import os, struct, sys, urllib.request

source = "https://raw.githubusercontent.com/unicode-org/icu/release-77-1/icu4c/source/data/brkitr/dictionaries/"
scripts = {"Thai": ("thaidict", 0xE00), "Lao": ("laodict", 0xE80), "Khmer": ("khmerdict", 0x1780), "Myanmar": ("burmesedict", 0x1000)}
longest = 20  # letters. there's hardly a longer one, and those are made of others
every_bit = (1 << 64) - 1


def words(text, first):
    found = set()
    for line in text.lstrip("\ufeff").splitlines():
        word = line.split("#")[0].strip()
        if word and len(word) <= longest and all(0 <= ord(c) - first < 128 for c in word):
            found.add(word)
    return sorted(found)


def places(word, first, seed, slots):  # the same as t_list::has()
    hash = seed
    for c in word:
        hash = (hash + ord(c) - first + 1) * 0x9E3779B97F4A7C15 & every_bit
    hash = (hash ^ hash >> 32) * 0xD6E8FEB86659FD93 & every_bit
    hash ^= hash >> 32
    turned = lambda bits: (hash << bits | hash >> (64 - bits)) & 0xFFFFFFFF
    return tuple((turned(21 * n) * slots >> 32) + n * slots for n in range(3)), (hash ^ hash >> 32) & 0xFFFF


def table(listed, first):  # three places for each word that together (xor) are its 16 bits. it takes a seed with which every word can have one of its own
    slots = len(listed) * 41 // 100 + 11
    for seed in range(1, 1000):
        entries = [places(word, first, seed, slots) for word in listed]
        count, mixed = [0] * (slots * 3), [0] * (slots * 3)
        for index, (at, bits) in enumerate(entries):
            for slot in at:
                count[slot] += 1
                mixed[slot] ^= index
        alone, order = [slot for slot in range(slots * 3) if count[slot] == 1], []
        while alone:
            slot = alone.pop()
            if count[slot] != 1:
                continue
            index = mixed[slot]
            order.append((index, slot))
            for other in entries[index][0]:
                count[other] -= 1
                mixed[other] ^= index
                if count[other] == 1:
                    alone.append(other)
        if len(order) == len(listed):
            break
    values = [0] * (slots * 3)
    for index, slot in reversed(order):
        at, bits = entries[index]
        values[slot] = bits ^ values[at[0]] ^ values[at[1]] ^ values[at[2]] ^ values[slot]
    return struct.pack("<HHIQ", first, longest, slots, seed) + struct.pack("<%dH" % len(values), *values)


for name, (file, first) in scripts.items():
    if len(sys.argv) > 1:
        text = open(os.path.join(sys.argv[1], file + ".txt"), encoding="utf-8").read()
    else:
        text = urllib.request.urlopen(source + file + ".txt").read().decode("utf-8")
    listed = words(text, first)
    data = table(listed, first)
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), name + ".words"), "wb") as out:
        out.write(data)
    print(name, len(listed), "words,", len(data) // 1024, "KB")
