/****************************************************************************
** Generated QML type registration code
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <QtQml/qqml.h>
#include <QtQml/qqmlmoduleregistration.h>

#if __has_include(<CoreInfo.h>)
#  include <CoreInfo.h>
#endif
#if __has_include(<FolderImport.h>)
#  include <FolderImport.h>
#endif
#if __has_include(<LibraryModel.h>)
#  include <LibraryModel.h>
#endif
#if __has_include(<ThemeBridge.h>)
#  include <ThemeBridge.h>
#endif


#if !defined(QT_STATIC)
#define Q_QMLTYPE_EXPORT Q_DECL_EXPORT
#else
#define Q_QMLTYPE_EXPORT
#endif
Q_QMLTYPE_EXPORT void qml_register_types_Rancha()
{
    QT_WARNING_PUSH QT_WARNING_DISABLE_DEPRECATED
    qmlRegisterTypesAndRevisions<CoreInfo>("Rancha", 1);
    qmlRegisterTypesAndRevisions<FolderImport>("Rancha", 1);
    qmlRegisterAnonymousType<QAbstractItemModel, 254>("Rancha", 1);
    qmlRegisterTypesAndRevisions<LibraryModel>("Rancha", 1);
    qmlRegisterTypesAndRevisions<ThemeBridge>("Rancha", 1);
    QT_WARNING_POP
    qmlRegisterModule("Rancha", 1, 0);
}

static const QQmlModuleRegistration ranchaRegistration("Rancha", qml_register_types_Rancha);
