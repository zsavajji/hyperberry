// Run as markup_test.cpp.
#include "Vcard.h"

#include <assert.h>
#include <stdio.h>

int main()
{
    assert(Vcard::phones("BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Anna\r\nTEL;TYPE=HOME,VOICE:06 123 4567\r\n"
                         "item1.TEL;TYPE=CELL:+39 333 123\r\n 4567\r\nEMAIL:a@b.c\r\nEND:VCARD\r\n")
           == (QStringList() << "+39 333 1234567" << "06 123 4567"));
    assert(Vcard::phones("begin:vcard\ntel;cell:333\nTEL:333\nTEL;VALUE=uri:tel:+44-7700\nEND:VCARD\nTEL:999\n")
           == (QStringList() << "333" << "+44-7700"));
    assert(Vcard::phones("BEGIN:VCARD\nFN:TEL:1\nNOTE:TEL 5\nEND:VCARD").isEmpty());
    const QString row = "TEL:348 699 0000\nX-HYPERBERRY-CALL:video"; // contacts-patch's
    assert(Vcard::phones(row) == QStringList("348 699 0000") && Vcard::call(row) == "video");
    assert(Vcard::call("TEL:1\nX-HYPERBERRY-CALL:audio") == "audio" && Vcard::call("TEL:1").isEmpty());
    assert(Vcard::call("NOTE:X-HYPERBERRY-CALL:audio").isEmpty() && Vcard::call("X-HYPERBERRY-CALL:audiox").isEmpty());
    puts("vcard: ok");
    return 0;
}
