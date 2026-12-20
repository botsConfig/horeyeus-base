// Prowseir for Android — installed extensions and the extension store. Extensions are the same .pext
// script-and-style files the desktop browser uses. by roman a. s. arco
package com.prowseir.browser.ui

import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import com.prowseir.browser.App
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.Net
import com.prowseir.browser.data.Secrets
import com.prowseir.browser.ext.ExtStoreApi
import com.prowseir.browser.ext.ExtStoreItem
import com.prowseir.browser.ext.Pext

class ExtensionsScreen(act: MainActivity) : Screen(act) {
    override val title = "Extensions"

    override fun content(): View = scroll { col ->
        val all = App.i.exts.all()
        if (all.isEmpty()) {
            col.addView(emptyState("puzzle", "No extensions yet. Add one from the store or from a .pext file."),
                lin(MATCH, WRAP, t = act.dp(32), b = act.dp(32)))
        } else {
            val rows = all.map { e ->
                val sw = PSwitch(act, p, e.enabled) { on ->
                    App.i.io.execute { try { App.i.exts.setEnabled(e.id, on) } catch (x: Exception) { } }
                }
                sw.contentDescription = e.name
                val scope = if (e.global) "all sites" else e.sitePattern
                row("puzzle", e.name, "v${e.version} · ${e.author} · $scope", sw) { details(e) }
            }
            group(col, *rows.toTypedArray())
        }
        val buttons = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
        buttons.addView(Ui.button(act, "Browse store", Btn.PRIMARY, p) { act.pushScreen(ExtStoreScreen(act)) })
        buttons.addView(Ui.button(act, "Add from file", Btn.DEFAULT, p) { act.pickExtensionFile() }, lin(WRAP, WRAP, l = act.dp(8)))
        col.addView(buttons, lin(MATCH, WRAP, t = act.dp(16)))
        col.addView(Ui.text(act, "Extensions are Prowseir .pext files: a script and a style sheet that run on the sites they " +
            "name. They are the same files the desktop browser uses. Chrome and Firefox extensions are not supported. " +
            "Changes apply to pages you open or reload afterwards.", 13f, p.muted), lin(MATCH, WRAP, t = act.dp(16)))
    }

    private fun details(e: Pext) {
        val s = Sheet(act).title(e.name)
        s.message((if (e.description.isBlank()) "No description." else e.description) +
            "\n\nVersion ${e.version} by ${e.author}\nRuns on: ${if (e.global) "all sites" else e.sitePattern}" +
            "\nScript: ${e.jsCode.length} characters · Style: ${e.cssCode.length} characters")
        s.action("trash", "Remove", p.danger) {
            App.i.io.execute {
                try { App.i.exts.remove(e.id) } catch (x: Exception) { }
                App.i.ui { reload() }
            }
        }
        s.show()
    }
}

class ExtStoreScreen(act: MainActivity) : Screen(act) {
    override val title = "Extension store"
    private var query = ""
    private var items: List<ExtStoreItem> = emptyList()
    private var error: String? = null
    private var loading = false
    private var loaded = false
    private var listCol: LinearLayout? = null
    private val api = ExtStoreApi(Net.ORIGIN) { Net.open(it) }
    private val search = Runnable { fetch() }

    override fun content(): View = scroll { col ->
        val field = Ui.input(act, p, "Search extensions")
        field.setText(query)
        field.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun afterTextChanged(s: Editable?) {
                query = s?.toString() ?: ""
                App.i.main.removeCallbacks(search)
                App.i.main.postDelayed(search, 400)
            }
        })
        col.addView(field, lin(MATCH, WRAP, b = act.dp(16)))
        val list = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        listCol = list
        col.addView(list, lin(MATCH, WRAP))
        if (!loaded) fetch() else render()
    }

    override fun onRemoved() = App.i.main.removeCallbacks(search)

    private fun fetch() {
        loading = true
        render()
        val q = query.trim()
        App.i.io.execute {
            val r = try { api.list(q, "all", "downloads") } catch (e: Exception) { null }
            App.i.ui {
                if (q != query.trim()) return@ui
                loading = false
                loaded = true
                if (r != null && r.ok) { items = r.items; error = null }
                else { items = emptyList(); error = r?.error ?: "The store could not be reached." }
                render()
            }
        }
    }

    private fun render() {
        val list = listCol ?: return
        list.removeAllViews()
        when {
            loading -> list.addView(Ui.text(act, "Loading…", 14f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(32)))
            error != null -> {
                list.addView(Ui.text(act, error ?: "", 14f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(32)))
                list.addView(Ui.button(act, "Try again", Btn.DEFAULT, p) { fetch() }, lin(WRAP, WRAP, t = act.dp(16), gravity = Gravity.CENTER_HORIZONTAL))
            }
            items.isEmpty() -> list.addView(emptyState("puzzle", "No extensions found."), lin(MATCH, WRAP, t = act.dp(32)))
            else -> {
                val rows = items.take(80).map { e ->
                    val installed = App.i.exts.find(e.id) != null
                    row("puzzle", e.name, "${e.author} · ${e.downloads} downloads" + if (e.description.isBlank()) "" else "\n" + e.description.take(120),
                        if (installed) Ui.pill(act, "Installed", p.ok) else null) { open(e) }
                }
                group(list, *rows.toTypedArray())
            }
        }
    }

    private fun open(e: ExtStoreItem) {
        val s = Sheet(act).title(e.name)
        s.message((if (e.description.isBlank()) "No description." else e.description) +
            "\n\nVersion ${e.version} by ${e.author}\nRuns on: ${e.sitePattern.ifBlank { "all sites" }}\n\n" +
            "An extension can read and change the pages it runs on. Install only what you trust.")
        s.buttons(
            Ui.button(act, "Cancel", Btn.GHOST, p) { s.dismiss() },
            Ui.button(act, if (App.i.exts.find(e.id) != null) "Update" else "Install", Btn.PRIMARY, p) { s.dismiss(); install(e) })
        s.show()
    }

    private fun install(e: ExtStoreItem) {
        act.toast("Installing ${e.name}…")
        App.i.io.execute {
            var msg: String
            try {
                val ext = api.download(e.id, App.i.secrets.get(Secrets.TOKEN))
                if (ext == null) msg = api.lastError ?: "This item cannot be installed on a phone."
                else { App.i.exts.installOrUpdate(ext); msg = "${e.name} installed" }
            } catch (x: Exception) { msg = x.message ?: "Install failed." }
            App.i.ui { act.toast(msg); render() }
        }
    }
}
