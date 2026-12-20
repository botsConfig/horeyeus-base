// Prowseir for Android — history, bookmarks and the download list in one small SQLite file. by roman a. s. arco
package com.prowseir.browser.data

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper

class HistoryRow(val url: String, val title: String, val visits: Int, val last: Long)
class BookmarkRow(val url: String, val title: String, val added: String)
class DownloadRow(val id: Long, val dm: Long, val url: String, val name: String, val mime: String, val time: Long)

class Db(ctx: Context) : SQLiteOpenHelper(ctx, "prowseir.db", null, 1) {
    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL("CREATE TABLE history(url TEXT PRIMARY KEY, title TEXT NOT NULL, visits INTEGER NOT NULL, last INTEGER NOT NULL)")
        db.execSQL("CREATE INDEX history_last ON history(last DESC)")
        db.execSQL("CREATE TABLE bookmarks(url TEXT PRIMARY KEY, title TEXT NOT NULL, added TEXT NOT NULL, pos INTEGER NOT NULL)")
        db.execSQL("CREATE TABLE downloads(id INTEGER PRIMARY KEY AUTOINCREMENT, dm INTEGER NOT NULL, url TEXT NOT NULL, name TEXT NOT NULL, mime TEXT NOT NULL, time INTEGER NOT NULL)")
    }

    override fun onUpgrade(db: SQLiteDatabase, old: Int, new: Int) {}

    private fun like(q: String): String = "%" + q.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + "%"

    // ── History ──────────────────────────────────────────────────────────────
    fun addVisit(url: String, title: String, now: Long = System.currentTimeMillis()) {
        val db = writableDatabase
        db.execSQL("INSERT INTO history(url,title,visits,last) VALUES(?,?,1,?) " +
            "ON CONFLICT(url) DO UPDATE SET visits=visits+1, last=excluded.last, " +
            "title=CASE WHEN excluded.title='' THEN title ELSE excluded.title END", arrayOf<Any>(url, title, now))
    }

    fun history(query: String, limit: Int, offset: Int = 0): List<HistoryRow> {
        val out = ArrayList<HistoryRow>()
        val c = if (query.isBlank()) readableDatabase.rawQuery(
            "SELECT url,title,visits,last FROM history ORDER BY last DESC LIMIT ? OFFSET ?", arrayOf(limit.toString(), offset.toString()))
        else readableDatabase.rawQuery(
            "SELECT url,title,visits,last FROM history WHERE url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\' ORDER BY last DESC LIMIT ? OFFSET ?",
            arrayOf(like(query), like(query), limit.toString(), offset.toString()))
        c.use { while (it.moveToNext()) out.add(HistoryRow(it.getString(0), it.getString(1), it.getInt(2), it.getLong(3))) }
        return out
    }

    fun topSites(limit: Int): List<HistoryRow> {
        val out = ArrayList<HistoryRow>()
        readableDatabase.rawQuery("SELECT url,title,visits,last FROM history ORDER BY visits DESC, last DESC LIMIT ?", arrayOf(limit.toString()))
            .use { while (it.moveToNext()) out.add(HistoryRow(it.getString(0), it.getString(1), it.getInt(2), it.getLong(3))) }
        return out
    }

    fun deleteHistory(url: String) { writableDatabase.delete("history", "url=?", arrayOf(url)) }
    fun clearHistory(since: Long = 0) { writableDatabase.delete("history", "last>=?", arrayOf(since.toString())) }

    /** Local candidates for the address bar: matching history rows and bookmarks. */
    fun suggest(query: String, limit: Int): List<SuggestEntry> {
        val out = ArrayList<SuggestEntry>()
        if (query.isBlank()) return out
        val l = like(query)
        readableDatabase.rawQuery("SELECT url,title FROM bookmarks WHERE url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\' LIMIT ?",
            arrayOf(l, l, limit.toString())).use {
            while (it.moveToNext()) out.add(SuggestEntry(it.getString(0), it.getString(1), 1, 0L, Kind.BOOKMARK))
        }
        readableDatabase.rawQuery("SELECT url,title,visits,last FROM history WHERE url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\' " +
            "ORDER BY visits DESC, last DESC LIMIT ?", arrayOf(l, l, limit.toString())).use {
            while (it.moveToNext()) out.add(SuggestEntry(it.getString(0), it.getString(1), it.getInt(2), it.getLong(3), Kind.HISTORY))
        }
        return out
    }

    // ── Bookmarks (same fields as the desktop bookmarks.tsv: url, title, added_at) ───────────────
    fun bookmarks(query: String = ""): List<BookmarkRow> {
        val out = ArrayList<BookmarkRow>()
        val c = if (query.isBlank()) readableDatabase.rawQuery("SELECT url,title,added FROM bookmarks ORDER BY pos", null)
        else readableDatabase.rawQuery("SELECT url,title,added FROM bookmarks WHERE url LIKE ? ESCAPE '\\' OR title LIKE ? ESCAPE '\\' ORDER BY pos",
            arrayOf(like(query), like(query)))
        c.use { while (it.moveToNext()) out.add(BookmarkRow(it.getString(0), it.getString(1), it.getString(2))) }
        return out
    }

    fun isBookmarked(url: String): Boolean =
        readableDatabase.rawQuery("SELECT 1 FROM bookmarks WHERE url=?", arrayOf(url)).use { it.moveToFirst() }

    private fun nextPos(db: SQLiteDatabase): Long =
        db.rawQuery("SELECT COALESCE(MAX(pos),0)+1 FROM bookmarks", null).use { if (it.moveToFirst()) it.getLong(0) else 1L }

    fun addBookmark(url: String, title: String, added: String) {
        val db = writableDatabase
        val v = ContentValues()
        v.put("url", clean(url)); v.put("title", clean(title)); v.put("added", clean(added)); v.put("pos", nextPos(db))
        db.insertWithOnConflict("bookmarks", null, v, SQLiteDatabase.CONFLICT_IGNORE)
    }

    fun updateBookmark(oldUrl: String, url: String, title: String) {
        val v = ContentValues()
        v.put("url", clean(url)); v.put("title", clean(title))
        writableDatabase.updateWithOnConflict("bookmarks", v, "url=?", arrayOf(oldUrl), SQLiteDatabase.CONFLICT_REPLACE)
    }

    fun removeBookmark(url: String) { writableDatabase.delete("bookmarks", "url=?", arrayOf(url)) }

    private fun clean(s: String): String = s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ').trim()

    fun exportBookmarksTsv(): String {
        val sb = StringBuilder()
        for (b in bookmarks()) sb.append(b.url).append('\t').append(b.title).append('\t').append(b.added).append('\n')
        return sb.toString()
    }

    /** Replaces all bookmarks with the rows of a desktop-format bookmarks.tsv, keeping its order. */
    fun importBookmarksTsv(tsv: String) {
        val db = writableDatabase
        db.beginTransaction()
        try {
            db.delete("bookmarks", null, null)
            var pos = 1L
            for (line in tsv.split('\n')) {
                val l = line.trimEnd('\r')
                if (l.isBlank()) continue
                val parts = l.split('\t')
                val url = parts[0].trim()
                if (url.isEmpty()) continue
                val v = ContentValues()
                v.put("url", url)
                v.put("title", parts.getOrElse(1) { "" })
                v.put("added", parts.getOrElse(2) { "" })
                v.put("pos", pos++)
                db.insertWithOnConflict("bookmarks", null, v, SQLiteDatabase.CONFLICT_IGNORE)
            }
            db.setTransactionSuccessful()
        } finally { db.endTransaction() }
    }

    // ── Downloads ────────────────────────────────────────────────────────────
    fun addDownload(dm: Long, url: String, name: String, mime: String) {
        val v = ContentValues()
        v.put("dm", dm); v.put("url", url); v.put("name", name); v.put("mime", mime); v.put("time", System.currentTimeMillis())
        writableDatabase.insert("downloads", null, v)
    }

    fun downloads(): List<DownloadRow> {
        val out = ArrayList<DownloadRow>()
        readableDatabase.rawQuery("SELECT id,dm,url,name,mime,time FROM downloads ORDER BY time DESC LIMIT 200", null).use {
            while (it.moveToNext()) out.add(DownloadRow(it.getLong(0), it.getLong(1), it.getString(2), it.getString(3), it.getString(4), it.getLong(5)))
        }
        return out
    }

    fun removeDownload(id: Long) { writableDatabase.delete("downloads", "id=?", arrayOf(id.toString())) }
    fun clearDownloads() { writableDatabase.delete("downloads", null, null) }
}
