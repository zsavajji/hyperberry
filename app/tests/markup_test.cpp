// Run with Qt 4 or 5 core (the Mac has none; a debian container with qtbase5-dev does):
//   g++ -fPIC -std=c++11 -I app/src $(pkg-config --cflags --libs Qt5Core) app/tests/markup_test.cpp -o /tmp/markup_test && /tmp/markup_test
#include "Markup.h"

#include <assert.h>
#include <stdio.h>

// Bold and italics name their font (Markup.h).
#define I "<span style=\"font-family:sans-serif\"><i>"
#define J "</i></span>"
#define B "<span style=\"font-family:sans-serif\"><b>"
#define C "</b></span>"

static void check(const char *in, const char *want)
{
    const QString got = Markup::html(QString::fromUtf8(in));
    if (got != QString::fromUtf8(want)) {
        printf("FAIL %s\n  want %s\n  got  %s\n", in, want, got.toUtf8().constData());
        assert(false);
    }
}

int main()
{
    check("*bold*", "" B "bold" C "");
    check("a *b* c", "a " B "b" C " c");
    check("_it_ ~gone~ `mono`", "" I "it" J " <s>gone</s> <tt>mono</tt>");
    check("```x\ny```", "<tt>x<br/>y</tt>");
    check("*_both_*", "" B "" I "both" J "" C "");
    check("(*x*) and *y*.", "(" B "x" C ") and " B "y" C ".");
    check("a < b *x* & c", "a &lt; b " B "x" C " &amp; c");
    check("`*kept*`", "<tt>*kept*</tt>");
    check("*two*\n*lines*", "" B "two" C "<br/>" B "lines" C "");
    // Not a style: nothing comes back and the Label shows the plain text.
    check("2*3*4", "");
    check("* a *", "");
    check("snake_case_name", "");
    check("*a\nb*", "");
    check("**", "");
    check("no marks at all", "");
    // A mention (a private-use char) is one word to the styles.
    check("*\xEE\x80\x80*", "" B "\xEE\x80\x80" C "");
    // A flag is our emoji font's alone: every style closes around it.
#define F "\xF3\xB0\x83\xA3"
    check("*go 🇮🇹 go*", "" B "go " C F B " go" C "");
    check("*🇮🇹* x", F " x");
    check("*a _b 🇮🇹 c_ d*", "" B "a " I "b " J "" C F B "" I " c" J " d" C "");
    check("~🇮🇹 x~ `y 🇮🇹`", F "<s> x</s> <tt>y </tt>" F "");
    // The composer's side: what marked() makes, html() styles.
    assert(Markup::marked("word", "*") == "*word*");
    assert(Markup::marked(" word ", "*") == " *word* ");
    assert(Markup::marked("two\n\n lines", "_") == "_two_\n\n _lines_");
    assert(Markup::marked("x\ny", "```") == "```x\ny```");
    assert(Markup::marked(" \n", "~") == " \n");
    assert(Markup::html(Markup::marked("two\n lines ", "~")) == "<s>two</s><br/> <s>lines</s> ");
    puts("ok");
    return 0;
}
