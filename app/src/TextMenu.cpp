#include "TextMenu.h"

#include <bb/PpsObject>
#include <bb/cascades/TextEditor>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QtDebug>

#include <cerrno>
#include <cstring>
#include <stdint.h>
#include <sys/elf.h>
#include <sys/link.h>
#include <sys/mman.h>

using namespace bb::cascades;

static TextMenu *menu = 0;

// Called by Cascades in the place of PpsObject::write and PpsObject::decode: a member function takes its object as the first argument.
// Our own calls still reach libbb's: only libbbcascades.so's table is changed.
static bool hookedWrite(bb::PpsObject *pps, const QByteArray &data)
{
    return pps->write(menu->request(data));
}

static QVariantMap hookedDecode(const QByteArray &raw, bool *ok)
{
    const QVariantMap message = bb::PpsObject::decode(raw, ok);
    menu->reply(message);
    return message;
}

static bool replaceSlot(uintptr_t slot, void *function)
{
    const uintptr_t page = slot & ~uintptr_t(0xfff); // the table is read-only once bound (GNU_RELRO)
    if (mprotect(reinterpret_cast<void *>(page), 0x1000, PROT_READ | PROT_WRITE) != 0) {
        qWarning("text menu: mprotect: %s", strerror(errno));
        return false;
    }
    *reinterpret_cast<void **>(slot) = function;
    return true;
}

// QNX's header defines the struct in namespace std and declares dl_iterate_phdr with a global one of the same name.
static int hookLibrary(const ::dl_phdr_info *object, size_t, void *data)
{
    const std::dl_phdr_info *info = reinterpret_cast<const std::dl_phdr_info *>(object);
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libbbcascades.so"))
        return 0;
    const uintptr_t base = info->dlpi_addr;
    uintptr_t symbols = 0, strings = 0, relocations = 0;
    size_t size = 0;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        if (info->dlpi_phdr[i].p_type != PT_DYNAMIC)
            continue;
        for (const Elf32_Dyn *d = reinterpret_cast<const Elf32_Dyn *>(base + info->dlpi_phdr[i].p_vaddr); d->d_tag != DT_NULL; ++d) {
            // The loader may have made the addresses absolute already.
            const uintptr_t at = d->d_un.d_ptr < base ? base + d->d_un.d_ptr : d->d_un.d_ptr;
            if (d->d_tag == DT_SYMTAB)
                symbols = at;
            else if (d->d_tag == DT_STRTAB)
                strings = at;
            else if (d->d_tag == DT_JMPREL)
                relocations = at;
            else if (d->d_tag == DT_PLTRELSZ)
                size = d->d_un.d_val;
        }
    }
    if (!symbols || !strings || !relocations)
        return 1;
    const Elf32_Rel *r = reinterpret_cast<const Elf32_Rel *>(relocations);
    for (const Elf32_Rel *end = r + size / sizeof *r; r != end; ++r) {
        const Elf32_Sym *symbol = reinterpret_cast<const Elf32_Sym *>(symbols) + ELF32_R_SYM(r->r_info);
        const char *name = reinterpret_cast<const char *>(strings) + symbol->st_name;
        void *function = 0;
        if (strcmp(name, "_ZN2bb9PpsObject5writeERK10QByteArray") == 0)
            function = reinterpret_cast<void *>(hookedWrite);
        else if (strcmp(name, "_ZN2bb9PpsObject6decodeERK10QByteArrayPb") == 0)
            function = reinterpret_cast<void *>(hookedDecode);
        if (function && replaceSlot(base + r->r_offset, function))
            ++*static_cast<int *>(data);
    }
    return 1;
}

TextMenu::TextMenu(QObject *parent)
    : QObject(parent), m_index(-1)
{
}

void TextMenu::hook()
{
    menu = this;
    int hooked = 0;
    dl_iterate_phdr(hookLibrary, &hooked);
    qDebug("text menu: %d of 2 calls hooked", hooked);
}

void TextMenu::watch(QObject *field)
{
    m_field = qobject_cast<TextArea *>(field);
}

// msg::show\nid::tsm4\ndat:json:{"className":"TextSelectionMenu","desc_obj":{"items":["cut","copy"], "areaX":1, ...
QByteArray TextMenu::request(const QByteArray &message)
{
    if (!message.contains("\"className\":\"TextSelectionMenu\""))
        return message;
    m_index = -1;
    qDebug() << "text menu: asked" << message;
    const int start = message.indexOf("\"items\":[") + 9;
    const int end = message.indexOf(']', start);
    const QByteArray items = message.mid(start, end - start);
    // Without Cut nothing is selected: the popup of a tap in the text, Select and Paste.
    if (start < 9 || end < 0 || !items.contains("\"cut\"") || !m_field || !m_field->isFocused())
        return message;
    m_index = items.count('"') / 2;
    // The dialog service draws it: the real path under /apps, not the one through our sandbox.
    const QString icon = "file://" + QFileInfo(QDir::currentPath() + "/app/native/assets/images/text_bold.png").canonicalFilePath();
    QByteArray out = message;
    out.insert(end, ",{\"icon\":\"" + icon.toUtf8() + "\",\"label\":\"" + tr("Bold").toUtf8() + "\"}");
    qDebug() << "text menu: sent" << out;
    return out;
}

void TextMenu::reply(const QVariantMap &message)
{
    const QVariantMap answer = message.value("@control").toMap().value("dat").toMap().value("resp_obj").toMap();
    if (!answer.contains("selectedIndices"))
        return;
    qDebug() << "text menu: answered" << message;
    const QVariantList chosen = answer.value("selectedIndices").toList();
    if (m_index >= 0 && chosen.size() == 1 && chosen.first().toInt() == m_index)
        QMetaObject::invokeMethod(this, "embolden", Qt::QueuedConnection); // after Cascades is done with the reply
    m_index = -1;
}

// ponytail: one pair of stars over the whole selection; WhatsApp styles a line at a time, so a selection over several needs one pair a line.
void TextMenu::embolden()
{
    if (!m_field)
        return;
    TextEditor *editor = m_field->editor();
    const QString selected = editor->selectedText();
    qDebug("text menu: bold, %d characters selected", selected.size());
    const QString core = selected.trimmed(); // a space inside the stars stops the style
    if (core.isEmpty())
        return;
    const int at = selected.indexOf(core);
    editor->insertPlainText(selected.left(at) + "*" + core + "*" + selected.mid(at + core.size()));
}
