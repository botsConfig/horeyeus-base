// Prowseir for Android — three-way bookmarks merge, exact port of the desktop merge_bookmarks. by roman a. s. arco
package com.prowseir.browser.account

/**
 * Three-way merge of bookmarks.tsv ("url \t title \t added_at" per line), keyed by URL.
 * Local order first, then remote additions. An entry deleted on one side and unchanged on the other is dropped;
 * an edited entry survives a delete. With no base (first sync) this is a union.
 */
object BookmarksMerge {

    private class Lines(val order: ArrayList<String>, val byUrl: HashMap<String, String>)

    /** Same rules as the desktop parser: split on '\n', drop one trailing '\r', empty URL or duplicate URL skipped. */
    private fun parse(tsv: String): Lines {
        val order = ArrayList<String>()
        val byUrl = HashMap<String, String>()
        var start = 0
        val n = tsv.length
        while (start < n) {
            var end = tsv.indexOf('\n', start)
            if (end < 0) end = n
            var line = tsv.substring(start, end)
            start = end + 1
            if (line.isNotEmpty() && line[line.length - 1] == '\r') line = line.substring(0, line.length - 1)
            val tab = line.indexOf('\t')
            val url = if (tab < 0) line else line.substring(0, tab)
            if (url.isEmpty() || byUrl.containsKey(url)) continue
            order.add(url)
            byUrl[url] = line
        }
        return Lines(order, byUrl)
    }

    fun merge(baseTsv: String, localTsv: String, remoteTsv: String): String {
        val base = parse(baseTsv)
        val local = parse(localTsv)
        val remote = parse(remoteTsv)
        val out = StringBuilder()
        val done = HashSet<String>()
        for (url in local.order) {
            val l = local.byUrl[url] ?: continue
            val b: String? = base.byUrl[url]
            val r: String? = remote.byUrl[url]
            done.add(url)
            if (r != null) {
                // keep the side that changed
                out.append(if (b != null && l == b) r else l).append('\n')
            } else if (b == null || l != b) {
                // added here, or edited here
                out.append(l).append('\n')
            }
            // else: deleted on the other device and unchanged here -> drop
        }
        for (url in remote.order) {
            if (done.contains(url)) continue
            val r = remote.byUrl[url] ?: continue
            val b: String? = base.byUrl[url]
            // added there, or edited there (deleted here but edited there: keep)
            if (b == null || r != b) out.append(r).append('\n')
        }
        return out.toString()
    }
}
