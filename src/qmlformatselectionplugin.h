#pragma once

#include <extensionsystem/iplugin.h>


namespace QmlFormatSelection::Internal {

class QmlFormatSelectionPlugin final : public ExtensionSystem::IPlugin
{
    Q_OBJECT

    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QtCreatorPlugin" FILE "QmlFormatSelection.json")

public:
    QmlFormatSelectionPlugin(void) = default;

    ~QmlFormatSelectionPlugin(void) final = default;

    void initialize(void) final;

    void extensionsInitialized(void) final;

    ShutdownFlag aboutToShutdown(void) final;

private:
    void formatSelection(void);
};

}  // namespace QmlFormatSelection::Internal
