# WebEngine must never appear in the editor's dynamic dependencies.
qtHaveModule(webenginecore):!contains(CONFIG, no_webengine) {
    renderworker.target = render-worker
    renderworker.commands = $(MKDIR) render-worker-build && cd render-worker-build && $(QMAKE) $$shell_quote($$PWD/worker.pro) && $(MAKE)
    renderworker.CONFIG += phony
    QMAKE_EXTRA_TARGETS += renderworker
    all.depends += render-worker
    QMAKE_EXTRA_TARGETS += all
    DEFINES += CORVUS_RENDER_WORKER
}
