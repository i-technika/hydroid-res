#!/usr/bin/env python3
"""Make src/core/PluralRulesTables.inc from the plurals.txt of AOSP's ICU.

Resources.getQuantityText picks an item of a <plurals> by the rules CLDR has for the language, which
ICU's PluralRules reads from external/icu/icu4c/source/data/misc/plurals.txt. This writes those of
the cardinal numbers as C++, for a quantity that is an int: n and i of a rule are its magnitude, and
v, w, f, t, e and c, which are of the digits after a point or of an exponent, are 0. ICU looks for
the rules of a language by its canonical code (ULocale.canonicalize), so this also writes the codes
that metadata.txt, beside it, has another for: tw is ak, and deu de.

Usage: python scripts/gen_plural_rules.py [<plurals.txt> <metadata.txt>]
Without the files it downloads those of COMMIT, of external/icu, from android.googlesource.com.
BRANCH is that of scripts/gen_locale_data.py, and COMMIT the commit of it in external/icu: raise
both together, and make the tables again. SdkBaselineTest wants the header of the tables to say
them, and the locale tables job of the full CI (.github/workflows/ci.yml) runs this and fails when
the tables it makes are not those in the repository.
"""

import base64
import re
import sys
import urllib.request
from pathlib import Path

from gen_locale_data import BRANCH, ROOT, rows

OUT = ROOT / "src" / "core" / "PluralRulesTables.inc"
COMMIT = "1e7e33d3e9d275174ee05ff172ad48c88b710106"
SOURCES = "icu4c/source/data/misc"
URL = f"https://android.googlesource.com/platform/external/icu/+/{COMMIT}/{SOURCES}/"
QUANTITIES = ["zero", "one", "two", "few", "many"]


def block(text, name):
    """What is between the braces of `name{ ... }`."""
    m = re.search(rf"(?<!\w){name}\{{", text)
    if not m:
        raise SystemExit(f"no {name}")
    depth = 1
    quoted = False
    for i in range(m.end(), len(text)):
        if text[i] == '"':
            quoted = not quoted
        elif not quoted and text[i] in "{}":
            depth += 1 if text[i] == "{" else -1
            if depth == 0:
                return text[m.end():i]
    raise SystemExit(f"{name} has no end")


def relation(text):
    """A relation of a rule, "n % 10 = 2..4,9", as C++, or as True or False if it is of an operand
    that is 0 for every int."""
    m = re.fullmatch(r"([nivwftec])(?: % (\d+))? (=|!=) (\d+(?:\.\.\d+)?(?:,\d+(?:\.\.\d+)?)*)", text)
    if not m:
        raise SystemExit(f"cannot read the relation {text!r}")
    operand, mod, sign, values = m.groups()
    ranges = [tuple(int(v) for v in (r.split("..") * 2)[:2]) for r in values.split(",")]
    if operand not in "ni":
        return any(first <= 0 <= last for first, last in ranges) == (sign == "=")
    n = f"{operand} % {mod}" if mod else operand
    if sign == "!=":
        return " && ".join(f"{n} != {first}" if first == last else f"!in({n}, {first}, {last})"
                           for first, last in ranges)
    return either(f"{n} == {first}" if first == last else f"in({n}, {first}, {last})"
                  for first, last in ranges)


def either(terms):
    """Those of `terms` that differ, joined by ||, in parentheses if there are more than one."""
    terms = list(dict.fromkeys(terms))
    return terms[0] if len(terms) == 1 else "(" + " || ".join(terms) + ")"


def condition(text):
    """A rule, relations joined by "and" within "or", as C++, or as True or False."""
    terms = []
    for part in text.split(" or "):
        both = [relation(r) for r in part.split(" and ")]
        if False in both:
            continue
        both = [r for r in both if r is not True]
        if not both:
            return True
        term = " && ".join(both)
        terms.append(f"({term})" if " && " in term else term)
    return either(terms) if terms else False


def read(index, name):
    """The file `name`, or the argument at `index` if there are any, without its comments."""
    if len(sys.argv) > 1:
        text = Path(sys.argv[index]).read_text(encoding="utf-8-sig")
    else:
        with urllib.request.urlopen(URL + name + "?format=TEXT", timeout=60) as response:
            text = base64.b64decode(response.read()).decode("utf-8-sig")
    return re.sub(r"^\s*//.*$", "", text, flags=re.M)


def aliases(text, rules):
    """The languages, "tw", or languages with a variant, "aa_saaho", that ICU takes for another, with
    that one, where it has other rules: `rules` has those of each language."""
    of = {}
    for name, body in re.findall(r"(\w+)\{([^{}]*(?:\{[^{}]*\}[^{}]*)*)\}",
                                 block(block(text, "alias"), "language")):
        of[name] = re.search(r'replacement\{"([a-z]+)', body)[1]
    if len(of) < 400:
        raise SystemExit(f"{len(of)} aliases")
    out = {}
    for name, language in of.items():
        # Of a Config: a region is no part of an alias that has rules, nor a third one.
        if not re.fullmatch(r"[a-z]{2,3}(_[a-z0-9]{5,8})?", name):
            continue
        while language in of:
            language = of[language]
        if rules.get(language) != rules.get(name.split("_")[0]):
            out[name] = language
    return sorted(out.items())


def main():
    if len(sys.argv) not in (1, 3):
        raise SystemExit(__doc__)
    text = read(1, "plurals.txt")
    metadata = read(2, "metadata.txt")

    locales = re.findall(r'(\w+)\{"(\w*)"\}', block(text, "locales"))
    if len(dict(locales)) != len(locales) or len(locales) < 200:
        raise SystemExit(f"{len(locales)} locales, or one given twice")
    rules = block(text, "rules")
    functions = []
    for name in sorted({s for _, s in locales}, key=lambda s: int(s.removeprefix("set"))):
        body = []
        for quantity, strings in re.findall(r'(\w+)\{\s*((?:"[^"]*"\s*)+)\}', block(rules, name)):
            rule = "".join(re.findall(r'"([^"]*)"', strings)).split("@")[0].strip()
            if quantity == "other":
                if rule:
                    raise SystemExit(f"{name} has a rule for other")
                continue
            if quantity not in QUANTITIES:
                raise SystemExit(f"{name} has the quantity {quantity}")
            when = condition(rule)
            if when is False:
                continue
            if when is True:
                raise SystemExit(f"{name} is {quantity} for every int")
            when = when[1:-1] if when[0] == "(" else when
            body.append(f"  if ({when}) return Quantity::{quantity.capitalize()};")
        n, i = (re.search(rf"\b{operand}\b", "".join(body)) for operand in "ni")
        arguments = f"uint32_t{' n' if n else ''}, int32_t{' i' if i else ''}"
        functions += [f"constexpr Quantity {name}({arguments}) {{", *body,
                      "  return Quantity::Other;", "}"]

    # Sorted as bytes, for a binary search.
    table = sorted((locale, name) for locale, name in locales if locale != "root")
    languages = aliases(metadata, dict(table))
    out = [
        "// Generated by scripts/gen_plural_rules.py. Do not edit.",
        "//",
        f"// The rules of cardinal numbers of AOSP's external/icu/{SOURCES}/plurals.txt,",
        f"// {BRANCH} at {COMMIT},",
        "// for a quantity with no digits after a point, and aliases of metadata.txt beside it:",
        "//   Copyright (C) 2016 and later: Unicode, Inc. and others.",
        "//   License & terms of use: http://www.unicode.org/copyright.html",
        "",
        "// clang-format off",
        *functions,
        "",
        f"// The rules of a language, or of one and its script or region. {len(table)} locales.",
        "constexpr PluralLocale kPluralLocales[] = {",
        rows(table, lambda v: f'{{"{v[0]}", {v[1]}}}', 6),
        "};",
        "",
        "// The language whose rules are those of another code for it, where they are not its own.",
        "constexpr PluralAlias kPluralAliases[] = {",
        rows(languages, lambda v: f'{{"{v[0]}", "{v[1]}"}}', 6),
        "};",
        "// clang-format on",
        "",
    ]
    OUT.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print(f"{len(table)} locales and {len(languages)} aliases -> {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
