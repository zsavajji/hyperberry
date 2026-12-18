#include "TextMenu.h"

#include "Markup.h"

#include <bb/cascades/TextEditor>
#include <bb/cascades/TouchEvent>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QStringList>
#include <QtDebug>

#include <cerrno>
#include <cstring>
#include <stdint.h>
#include <sys/elf.h>
#include <sys/link.h>
#include <sys/mman.h>

using namespace bb::cascades;

struct Style {
    const char *icon;
    const char *label;
    const char *mark;
};
// The submenu's item indices match this table up to Format.
enum Action { Back, Bold, Italic, Strike, Mono, Format };
static const Style styles[] = {
    { "text_back", QT_TRANSLATE_NOOP("TextMenu", "Back"), "" },
    { "text_bold", QT_TRANSLATE_NOOP("TextMenu", "Bold"), "*" },
    { "text_italic", QT_TRANSLATE_NOOP("TextMenu", "Italic"), "_" },
    { "text_strike", QT_TRANSLATE_NOOP("TextMenu", "Strikethrough"), "~" },
    { "text_mono", QT_TRANSLATE_NOOP("TextMenu", "Monospace"), "```" },
    { "text_format", QT_TRANSLATE_NOOP("TextMenu", "Format"), "" },
};

static TextMenu *menu = 0;

// Called by Cascades in the place of PpsObject::write and PpsObject::decode: a member function takes its object as the first argument.
// Our own calls still reach libbb's: only libbbcascades.so's table is changed.
static bool hookedWrite(bb::PpsObject *pps, const QByteArray &data)
{
    return pps->write(menu->request(pps, data));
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

// The dialog service reads icons from the real path under /apps.
static QString imagesPath()
{
    return QFileInfo(QDir::currentPath() + "/app/native/assets/images").canonicalFilePath();
}

// styles[from, to) as the popup's items.
static QByteArray itemsJson(int from, int to)
{
    const QString images = imagesPath();
    QStringList items;
    for (int i = from; i < to; ++i)
        items << QString("{\"icon\":\"file://%1/%2.png\",\"label\":\"%3\"}").arg(images, styles[i].icon, TextMenu::tr(styles[i].label));
    return items.join(",").toUtf8();
}

// Where the items of a request start and end, between the brackets: msg::show\nid::cascadestsm1\ndat:json:{"className":
// "TextSelectionMenu","desc_obj":{"items":["cut","copy"], "areaX":1, ...
static bool findItems(const QByteArray &message, int &start, int &end)
{
    start = message.indexOf("\"items\":[");
    if (start < 0)
        return false;
    start += 9;
    end = message.indexOf(']', start);
    return end >= 0;
}

// The tapped item's index in a popup's reply, -1 for none (a tap outside).
static int chosen(const QVariantMap &answer)
{
    const QVariantList indices = answer.value("selectedIndices").toList();
    if (indices.size() != 1)
        return -1;
    bool ok;
    const int index = indices.first().toInt(&ok);
    return ok ? index : -1;
}

static QVariantMap answerIn(const QVariantMap &message, const QByteArray &id)
{
    const QVariantMap control = message.value("@control").toMap();
    if (control.value("res").toString() != "show" || control.value("id").toByteArray() != id)
        return QVariantMap();
    return control.value("dat").toMap().value("resp_obj").toMap();
}

TextMenu::TextMenu(QObject *parent)
    : QObject(parent), m_formatIndex(-1), m_dialog("/pps/services/dialog/control"), m_longPressSequence(0)
{
    connect(&m_dialog, SIGNAL(readyRead()), this, SLOT(popupReply()));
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
    TextArea *area = qobject_cast<TextArea *>(field);
    if (area == m_field)
        return;
    closeMenu();
    if (m_field)
        disconnect(m_field->editor(), 0, this, 0);
    m_field = area;
    if (area)
        connect(area->editor(), SIGNAL(selectedTextChanged(QString)), this, SLOT(closeMenu()));
}

void TextMenu::rememberTouch(QObject *field, QObject *event)
{
    const TouchEvent *touch = qobject_cast<TouchEvent *>(event);
    if (!touch)
        return;
    m_touchedField = qobject_cast<TextArea *>(field);
    m_touchPosition = QPointF(touch->screenX(), touch->screenY());
}

void TextMenu::showLongPress(QObject *field)
{
    TextArea *area = qobject_cast<TextArea *>(field);
    if (!area || area != m_touchedField || !area->isEnabled())
        return;
    m_touchedField = 0;
    watch(area);
    closeMenu();
    m_longPressField = area;
    // Let Cascades finish aborting the side menu before asking the dialog service to show the toolbar.
    QMetaObject::invokeMethod(this, "openLongPress", Qt::QueuedConnection, Q_ARG(QPointF, m_touchPosition));
}

QByteArray TextMenu::request(bb::PpsObject *dialog, const QByteArray &message)
{
    int start, end;
    if (!message.contains("\"className\":\"TextSelectionMenu\"") || !findItems(message, start, end))
        return message;
    closeMenu();
    const QByteArray items = message.mid(start, end - start);
    // Without Cut nothing is selected: the popup of a tap in the text, Select and Paste.
    if (!items.contains("\"cut\"") || !m_field || !m_field->isFocused())
        return message;
    const int idLine = message.indexOf("\nid::");
    const int idStart = idLine + 5;
    const int idEnd = message.indexOf('\n', idStart);
    if (idLine < 0 || idEnd <= idStart)
        return message;

    m_mainDialog = dialog;
    m_mainId = message.mid(idStart, idEnd - idStart);
    m_formatIndex = items.count('"') / 2;
    m_mainRequest = message;
    m_mainRequest.insert(end, "," + itemsJson(Format, Format + 1));
    return m_mainRequest;
}

void TextMenu::reply(const QVariantMap &message)
{
    if (m_mainId.isEmpty() || !m_submenuId.isEmpty())
        return;
    const QVariantMap answer = answerIn(message, m_mainId);
    if (!answer.contains("selectedIndices"))
        return;
    if (chosen(answer) == m_formatIndex)
        QMetaObject::invokeMethod(this, "openFormat", Qt::QueuedConnection, Q_ARG(QByteArray, m_mainId));
    else
        closeMenu();
}

void TextMenu::apply(int style)
{
    qDebug("text menu: %s", styles[style].label);
    const QString selected = m_field->editor()->selectedText();
    const QString marked = Markup::marked(selected, styles[style].mark);
    if (marked != selected)
        m_field->editor()->insertPlainText(marked);
}

bool TextMenu::openDialog()
{
    if (m_dialog.isOpen() || m_dialog.open())
        return true;
    qWarning() << "text menu: no dialog service:" << m_dialog.errorString();
    return false;
}

// Run after Cascades handles the reply, if the same selection menu is still current.
void TextMenu::openFormat(const QByteArray &id)
{
    if (id != m_mainId || !m_mainDialog || !m_field || !m_field->isFocused() || !m_submenuId.isEmpty())
        return;
    int start, end;
    if (!findItems(m_mainRequest, start, end))
        return;
    if (!openDialog())
        return;
    QByteArray message = m_mainRequest;
    message.replace(start, end - start, itemsJson(Back, Format));
    const QByteArray submenuId = "hyperberryformat-" + m_mainId;
    message.replace(message.indexOf("\nid::") + 5, m_mainId.size(), submenuId);
    if (m_dialog.write(message))
        m_submenuId = submenuId;
}

enum LongPressAction { AttachItem, DeleteAllItem };

void TextMenu::openLongPress(const QPointF &position)
{
    if (!m_longPressField || !m_longPressField->isEnabled() || !openDialog())
        return;

    const QString images = "file://" + imagesPath();
    QVariantMap attach, deleteAll;
    attach.insert("icon", images + "/text_attach.png");
    attach.insert("label", tr("Attach"));
    deleteAll.insert("icon", images + "/text_delete.png");
    deleteAll.insert("label", tr("Delete all text"));

    QVariantMap desc, payload;
    desc.insert("items", QVariantList() << attach << deleteAll);
    desc.insert("areaX", qRound(position.x()));
    desc.insert("areaY", qRound(position.y()));
    desc.insert("areaWidth", 1);
    desc.insert("areaHeight", 1);
    desc.insert("restrictLeft", 0);
    desc.insert("restrictTop", 0);
    desc.insert("restrictRight", 0);
    desc.insert("restrictBottom", 0);
    payload.insert("className", "TextSelectionMenu");
    payload.insert("desc_obj", desc);

    const QByteArray id = "hyperberryhold-" + QByteArray::number(++m_longPressSequence);
    if (m_dialog.write(bb::PpsObject::encodeMessage("show", QString::fromLatin1(id), payload)))
        m_longPressId = id;
    else
        qWarning() << "text menu: could not show the long-press toolbar:" << m_dialog.errorString();
}

void TextMenu::longPressReply(const QVariantMap &message)
{
    const QVariantMap answer = answerIn(message, m_longPressId);
    if (answer.isEmpty())
        return;
    const int action = chosen(answer);
    TextArea *field = m_longPressField.data();
    m_longPressField = 0;
    m_longPressId.clear();
    if (!field || !field->isEnabled() || answer.value("canceledByBackTap").toBool())
        return;
    if (action == AttachItem) {
        m_attachToast.setBody(tr("Test action: Attach"));
        m_attachToast.show();
    } else if (action == DeleteAllItem) {
        field->setText(QString());
    }
}

void TextMenu::popupReply()
{
    const QVariantMap message = bb::PpsObject::decode(m_dialog.read());
    if (!m_longPressId.isEmpty()) {
        longPressReply(message);
        return;
    }
    const QVariantMap answer = answerIn(message, m_submenuId);
    if (answer.isEmpty() || m_submenuId.isEmpty())
        return;
    m_submenuId.clear();
    const int style = chosen(answer);
    if (m_field && m_field->isFocused()) {
        // Cascades keeps its handler after the Format tap. Use its dialog again so the editing actions still go to Cascades.
        if (style == Back && m_mainDialog && m_mainDialog->write(m_mainRequest))
            return;
        if (style >= Bold && style <= Mono)
            apply(style);
    }
    closeMenu();
}

void TextMenu::cancelPopup(QByteArray &id)
{
    if (id.isEmpty())
        return;
    const QByteArray canceled = id;
    id.clear();
    m_dialog.write("msg::cancel\ndat:json:{\"id\":\"" + canceled + "\"}");
}

void TextMenu::closeMenu()
{
    m_mainDialog = 0;
    m_mainId.clear();
    m_mainRequest.clear();
    m_formatIndex = -1;
    m_longPressField = 0;
    cancelPopup(m_submenuId);
    cancelPopup(m_longPressId);
}
