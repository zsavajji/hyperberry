"""Writes app/assets/emoji-names/<language>.txt for the emoji search (EmojiSearch.h) in the app's other languages: one line for each
emoji of emojiNames.h, in its order, "name<TAB>other words", from Unicode's CLDR annotations, folded as EmojiSearch::fold does. The
English names are emojiNames.h's. Run after gen-emoji.py; downloads what it reads (about 6 MB, from the pinned commit).

    python3 -I scripts/gen-emoji-local.py
"""
import concurrent.futures
import json
import os
import re
import unicodedata
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = "https://raw.githubusercontent.com/unicode-org/cldr-json/7d2b9cb11cec08f4d333ad73209deb3df0711c3b/"
LANGUAGES = "it fr de es ru uk pl hi id vi".split()  # app/hyperberry.pro's TRANSLATIONS
PLAIN = str.maketrans({"đ": "d", "ł": "l", "ø": "o", "ı": "i", "ß": "ss", "œ": "oe", "æ": "ae"})


def fold(text):
    """Lower case, no accents, words apart by one space: keep it the same as EmojiSearch::fold."""
    text = "".join(c for c in unicodedata.normalize("NFKD", text.lower()) if not 0x300 <= ord(c) <= 0x36F).translate(PLAIN)
    text = re.sub("[\u200c\u200d\ufe0f]", "", text)
    return " ".join("".join(c if unicodedata.category(c)[0] in "LMN" or c in "+-" else " " for c in text).split())


def read(path):
    with urllib.request.urlopen(BASE + path, timeout=60) as r:
        return r.read().decode("utf-8")


def language(lang):
    all_ = json.loads(read("cldr-json/cldr-annotations-full/annotations/%s/annotations.json" % lang))["annotations"]["annotations"]
    all_.update(json.loads(read("cldr-json/cldr-annotations-derived-full/annotationsDerived/%s/annotations.json" % lang))
                ["annotationsDerived"]["annotations"])
    return lang, all_


def main():
    with open(ROOT + "/app/src/emojiNames.h", encoding="utf-8") as f:
        emoji = re.findall(r'^    \{ "([^"]+)", "', f.read(), re.M)
    assert len(emoji) > 1600
    out = ROOT + "/app/assets/emoji-names"
    os.makedirs(out, exist_ok=True)
    with open(out + "/LICENSE.txt", "w", encoding="utf-8") as f:
        f.write(read("LICENSE"))
    with concurrent.futures.ThreadPoolExecutor(5) as pool:
        for lang, known in pool.map(language, LANGUAGES):
            lines, missing = [], 0
            for e in emoji:
                a = known.get(e) or known.get(e.replace("\uFE0F", "")) or {}
                missing += not a
                name = fold(" ".join(a.get("tts", [])))
                own = set(name.split())
                words = [w for w in dict.fromkeys(fold(" ".join(a.get("default", []))).split()) if w not in own]
                lines.append(name + ("\t" + " ".join(words) if words else ""))
            assert missing < 20, (lang, missing)
            with open("%s/%s.txt" % (out, lang), "w", encoding="utf-8") as f:
                f.write("\n".join(lines) + "\n")
            print("%s: %d KB, %d without a name" % (lang, os.path.getsize("%s/%s.txt" % (out, lang)) // 1024, missing))


if __name__ == "__main__":
    main()
