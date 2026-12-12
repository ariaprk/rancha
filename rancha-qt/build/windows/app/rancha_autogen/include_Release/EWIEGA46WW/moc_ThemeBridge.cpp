/****************************************************************************
** Meta object code from reading C++ file 'ThemeBridge.h'
**
** Created by: The Qt Meta Object Compiler version 68 (Qt 6.8.3)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../../../../app/ThemeBridge.h"
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'ThemeBridge.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 68
#error "This file was generated using the moc from 6.8.3. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

#ifndef Q_CONSTINIT
#define Q_CONSTINIT
#endif

QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QT_WARNING_DISABLE_GCC("-Wuseless-cast")
namespace {
struct qt_meta_tag_ZN11ThemeBridgeE_t {};
} // unnamed namespace


#ifdef QT_MOC_HAS_STRINGDATA
static constexpr auto qt_meta_stringdata_ZN11ThemeBridgeE = QtMocHelpers::stringData(
    "ThemeBridge",
    "QML.Element",
    "auto",
    "QML.Singleton",
    "true",
    "changed",
    "",
    "accentPresets",
    "QVariantList",
    "mode",
    "accent",
    "corners",
    "glass",
    "motion",
    "ambientGlow",
    "isDark",
    "bg",
    "surface",
    "surface2",
    "text",
    "textDim",
    "border",
    "glassColor",
    "glassBorder",
    "accentColor",
    "accentFrom",
    "accentTo",
    "lightCenter",
    "shadeBottom",
    "ambientStrength",
    "radius",
    "radiusSmall",
    "fastMs",
    "medMs",
    "hoverScale",
    "fontBold"
);
#else  // !QT_MOC_HAS_STRINGDATA
#error "qtmochelpers.h not found or too old."
#endif // !QT_MOC_HAS_STRINGDATA

Q_CONSTINIT static const uint qt_meta_data_ZN11ThemeBridgeE[] = {

 // content:
      12,       // revision
       0,       // classname
       2,   14, // classinfo
       2,   18, // methods
      27,   32, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       1,       // signalCount

 // classinfo: key, value
       1,    2,
       3,    4,

 // signals: name, argc, parameters, tag, flags, initial metatype offsets
       5,    0,   30,    6, 0x06,   28 /* Public */,

 // methods: name, argc, parameters, tag, flags, initial metatype offsets
       7,    0,   31,    6, 0x102,   29 /* Public | MethodIsConst  */,

 // signals: parameters
    QMetaType::Void,

 // methods: parameters
    0x80000000 | 8,

 // properties: name, type, flags, notifyId, revision
       9, QMetaType::QString, 0x00015103, uint(0), 0,
      10, QMetaType::QString, 0x00015103, uint(0), 0,
      11, QMetaType::QString, 0x00015103, uint(0), 0,
      12, QMetaType::QString, 0x00015103, uint(0), 0,
      13, QMetaType::QString, 0x00015103, uint(0), 0,
      14, QMetaType::Bool, 0x00015103, uint(0), 0,
      15, QMetaType::Bool, 0x00015001, uint(0), 0,
      16, QMetaType::QColor, 0x00015001, uint(0), 0,
      17, QMetaType::QColor, 0x00015001, uint(0), 0,
      18, QMetaType::QColor, 0x00015001, uint(0), 0,
      19, QMetaType::QColor, 0x00015001, uint(0), 0,
      20, QMetaType::QColor, 0x00015001, uint(0), 0,
      21, QMetaType::QColor, 0x00015001, uint(0), 0,
      22, QMetaType::QColor, 0x00015001, uint(0), 0,
      23, QMetaType::QColor, 0x00015001, uint(0), 0,
      24, QMetaType::QColor, 0x00015001, uint(0), 0,
      25, QMetaType::QColor, 0x00015001, uint(0), 0,
      26, QMetaType::QColor, 0x00015001, uint(0), 0,
      27, QMetaType::QColor, 0x00015001, uint(0), 0,
      28, QMetaType::QColor, 0x00015001, uint(0), 0,
      29, QMetaType::QReal, 0x00015001, uint(0), 0,
      30, QMetaType::QReal, 0x00015001, uint(0), 0,
      31, QMetaType::QReal, 0x00015001, uint(0), 0,
      32, QMetaType::Int, 0x00015001, uint(0), 0,
      33, QMetaType::Int, 0x00015001, uint(0), 0,
      34, QMetaType::QReal, 0x00015001, uint(0), 0,
      35, QMetaType::QString, 0x00015401, uint(-1), 0,

       0        // eod
};

Q_CONSTINIT const QMetaObject ThemeBridge::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_ZN11ThemeBridgeE.offsetsAndSizes,
    qt_meta_data_ZN11ThemeBridgeE,
    qt_static_metacall,
    nullptr,
    qt_metaTypeArray<
        // property 'mode'
        QString,
        // property 'accent'
        QString,
        // property 'corners'
        QString,
        // property 'glass'
        QString,
        // property 'motion'
        QString,
        // property 'ambientGlow'
        bool,
        // property 'isDark'
        bool,
        // property 'bg'
        QColor,
        // property 'surface'
        QColor,
        // property 'surface2'
        QColor,
        // property 'text'
        QColor,
        // property 'textDim'
        QColor,
        // property 'border'
        QColor,
        // property 'glassColor'
        QColor,
        // property 'glassBorder'
        QColor,
        // property 'accentColor'
        QColor,
        // property 'accentFrom'
        QColor,
        // property 'accentTo'
        QColor,
        // property 'lightCenter'
        QColor,
        // property 'shadeBottom'
        QColor,
        // property 'ambientStrength'
        qreal,
        // property 'radius'
        qreal,
        // property 'radiusSmall'
        qreal,
        // property 'fastMs'
        int,
        // property 'medMs'
        int,
        // property 'hoverScale'
        qreal,
        // property 'fontBold'
        QString,
        // Q_OBJECT / Q_GADGET
        ThemeBridge,
        // method 'changed'
        void,
        // method 'accentPresets'
        QVariantList
    >,
    nullptr
} };

void ThemeBridge::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<ThemeBridge *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->changed(); break;
        case 1: { QVariantList _r = _t->accentPresets();
            if (_a[0]) *reinterpret_cast< QVariantList*>(_a[0]) = std::move(_r); }  break;
        default: ;
        }
    }
    if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _q_method_type = void (ThemeBridge::*)();
            if (_q_method_type _q_method = &ThemeBridge::changed; *reinterpret_cast<_q_method_type *>(_a[1]) == _q_method) {
                *result = 0;
                return;
            }
        }
    }
    if (_c == QMetaObject::ReadProperty) {
        void *_v = _a[0];
        switch (_id) {
        case 0: *reinterpret_cast< QString*>(_v) = _t->mode(); break;
        case 1: *reinterpret_cast< QString*>(_v) = _t->accent(); break;
        case 2: *reinterpret_cast< QString*>(_v) = _t->corners(); break;
        case 3: *reinterpret_cast< QString*>(_v) = _t->glass(); break;
        case 4: *reinterpret_cast< QString*>(_v) = _t->motion(); break;
        case 5: *reinterpret_cast< bool*>(_v) = _t->ambientGlow(); break;
        case 6: *reinterpret_cast< bool*>(_v) = _t->isDark(); break;
        case 7: *reinterpret_cast< QColor*>(_v) = _t->bg(); break;
        case 8: *reinterpret_cast< QColor*>(_v) = _t->surface(); break;
        case 9: *reinterpret_cast< QColor*>(_v) = _t->surface2(); break;
        case 10: *reinterpret_cast< QColor*>(_v) = _t->text(); break;
        case 11: *reinterpret_cast< QColor*>(_v) = _t->textDim(); break;
        case 12: *reinterpret_cast< QColor*>(_v) = _t->border(); break;
        case 13: *reinterpret_cast< QColor*>(_v) = _t->glassColor(); break;
        case 14: *reinterpret_cast< QColor*>(_v) = _t->glassBorder(); break;
        case 15: *reinterpret_cast< QColor*>(_v) = _t->accentColor(); break;
        case 16: *reinterpret_cast< QColor*>(_v) = _t->accentFrom(); break;
        case 17: *reinterpret_cast< QColor*>(_v) = _t->accentTo(); break;
        case 18: *reinterpret_cast< QColor*>(_v) = _t->lightCenter(); break;
        case 19: *reinterpret_cast< QColor*>(_v) = _t->shadeBottom(); break;
        case 20: *reinterpret_cast< qreal*>(_v) = _t->ambientStrength(); break;
        case 21: *reinterpret_cast< qreal*>(_v) = _t->radius(); break;
        case 22: *reinterpret_cast< qreal*>(_v) = _t->radiusSmall(); break;
        case 23: *reinterpret_cast< int*>(_v) = _t->fastMs(); break;
        case 24: *reinterpret_cast< int*>(_v) = _t->medMs(); break;
        case 25: *reinterpret_cast< qreal*>(_v) = _t->hoverScale(); break;
        case 26: *reinterpret_cast< QString*>(_v) = _t->fontBold(); break;
        default: break;
        }
    }
    if (_c == QMetaObject::WriteProperty) {
        void *_v = _a[0];
        switch (_id) {
        case 0: _t->setMode(*reinterpret_cast< QString*>(_v)); break;
        case 1: _t->setAccent(*reinterpret_cast< QString*>(_v)); break;
        case 2: _t->setCorners(*reinterpret_cast< QString*>(_v)); break;
        case 3: _t->setGlass(*reinterpret_cast< QString*>(_v)); break;
        case 4: _t->setMotion(*reinterpret_cast< QString*>(_v)); break;
        case 5: _t->setAmbientGlow(*reinterpret_cast< bool*>(_v)); break;
        default: break;
        }
    }
}

const QMetaObject *ThemeBridge::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *ThemeBridge::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_ZN11ThemeBridgeE.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int ThemeBridge::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 2)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 2;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 2)
            *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType();
        _id -= 2;
    }
    if (_c == QMetaObject::ReadProperty || _c == QMetaObject::WriteProperty
            || _c == QMetaObject::ResetProperty || _c == QMetaObject::BindableProperty
            || _c == QMetaObject::RegisterPropertyMetaType) {
        qt_static_metacall(this, _c, _id, _a);
        _id -= 27;
    }
    return _id;
}

// SIGNAL 0
void ThemeBridge::changed()
{
    QMetaObject::activate(this, &staticMetaObject, 0, nullptr);
}
QT_WARNING_POP
