// Prowseir for Android — tracker and ad shield: host blocklist lookup, https upgrade and tracking-parameter stripping. by roman a. s. arco
package com.prowseir.browser.shield

import java.io.BufferedReader
import java.io.InputStream
import java.io.InputStreamReader
import java.nio.charset.StandardCharsets
import java.util.HashSet
import java.util.Locale

/**
 * Decides whether a sub-request should be blocked. The lookup is a plain [HashSet] walk over the parent domains of
 * the request host (no regex, no list scan), so it is cheap enough to run for every request on a WebView worker
 * thread. The set is never modified after construction, which makes one instance safe to share between threads.
 */
class Shield(hosts: Set<String>) {

    enum class Level { OFF, STANDARD, STRICT }

    private val listed: HashSet<String> = HashSet(hosts)

    /** Number of listed hosts. */
    val size: Int get() = listed.size

    /** True when [host] or one of its parent domains is on the list (exact host, then each parent, never a bare TLD). */
    fun isListed(host: String): Boolean {
        val h = normalizeHost(host)
        if (h.isEmpty()) return false
        return walk(h)
    }

    /**
     * True when the request to [requestHost] made by a page on [pageHost] should be blocked at [level].
     * OFF never blocks. STRICT blocks every listed host. STANDARD blocks a listed host only when it is third-party
     * to the page, i.e. its registrable domain differs from the page's (an unknown page host counts as third-party).
     */
    fun blocks(requestHost: String, pageHost: String, level: Level): Boolean {
        if (level == Level.OFF) return false
        val rh = normalizeHost(requestHost)
        if (rh.isEmpty()) return false
        if (!walk(rh)) return false
        if (level == Level.STRICT) return true
        val ph = normalizeHost(pageHost)
        if (ph.isEmpty()) return true
        return registrableDomain(rh) != registrableDomain(ph)
    }

    /** See [Companion.upgradeToHttps]. */
    fun upgradeToHttps(url: String): String? = Companion.upgradeToHttps(url)

    /** See [Companion.stripTrackingParams]. */
    fun stripTrackingParams(url: String): String = Companion.stripTrackingParams(url)

    private fun walk(host: String): Boolean {
        var start = 0
        while (true) {
            val candidate = if (start == 0) host else host.substring(start)
            if (listed.contains(candidate)) return true
            val dot = host.indexOf('.', start)
            if (dot < 0) return false
            start = dot + 1
            // do not look up the bare TLD
            if (host.indexOf('.', start) < 0) return false
        }
    }

    companion object {

        /** Suffixes made of two labels under which people register names (co.uk, com.au, github.io ...). */
        private val MULTI_PART_SUFFIXES: HashSet<String> = hashSetOf(
            // United Kingdom
            "co.uk", "org.uk", "ac.uk", "gov.uk", "me.uk", "ltd.uk", "plc.uk", "net.uk", "sch.uk", "nhs.uk",
            // Australia, New Zealand
            "com.au", "net.au", "org.au", "edu.au", "gov.au", "id.au", "asn.au",
            "co.nz", "org.nz", "net.nz", "govt.nz", "ac.nz", "geek.nz", "school.nz",
            // Japan, Korea, China, Hong Kong, Taiwan, Singapore
            "co.jp", "ne.jp", "or.jp", "ac.jp", "go.jp", "ad.jp", "ed.jp", "gr.jp",
            "co.kr", "or.kr", "ne.kr", "go.kr", "ac.kr", "re.kr",
            "com.cn", "net.cn", "org.cn", "gov.cn", "edu.cn", "ac.cn",
            "com.hk", "org.hk", "edu.hk", "net.hk", "gov.hk", "idv.hk",
            "com.tw", "org.tw", "net.tw", "edu.tw", "gov.tw", "idv.tw",
            "com.sg", "edu.sg", "org.sg", "net.sg", "gov.sg",
            // India, South-East Asia, Middle East, Africa
            "co.in", "net.in", "org.in", "firm.in", "gen.in", "ind.in", "ac.in", "gov.in", "edu.in", "res.in",
            "com.my", "net.my", "org.my", "edu.my", "gov.my",
            "co.id", "or.id", "web.id", "ac.id", "go.id", "my.id",
            "co.th", "or.th", "in.th", "ac.th", "go.th",
            "com.vn", "net.vn", "org.vn", "edu.vn", "gov.vn",
            "com.ph", "net.ph", "org.ph", "edu.ph", "gov.ph",
            "com.pk", "net.pk", "org.pk", "edu.pk", "gov.pk",
            "com.bd", "net.bd", "org.bd", "edu.bd", "gov.bd",
            "com.lk", "com.np",
            "co.il", "org.il", "net.il", "ac.il", "gov.il", "muni.il",
            "com.sa", "net.sa", "org.sa", "edu.sa", "gov.sa",
            "com.eg", "net.eg", "org.eg", "edu.eg", "gov.eg",
            "com.tr", "net.tr", "org.tr", "edu.tr", "gov.tr", "gen.tr", "web.tr",
            "co.za", "org.za", "net.za", "gov.za", "ac.za", "web.za",
            "com.ng", "org.ng", "net.ng", "edu.ng", "gov.ng",
            "co.ke", "or.ke", "ac.ke", "go.ke", "ne.ke",
            "co.tz", "co.ug", "co.zw", "co.zm", "co.ma", "com.gh", "com.dz", "com.tn",
            "com.kw", "com.qa", "com.bh", "com.om", "com.jo", "com.lb",
            // Latin America
            "com.br", "net.br", "org.br", "gov.br", "edu.br", "art.br", "blog.br", "eco.br", "emp.br", "eng.br",
            "com.mx", "org.mx", "gob.mx", "edu.mx", "net.mx",
            "com.ar", "net.ar", "org.ar", "gob.ar", "edu.ar", "gov.ar",
            "com.co", "net.co", "org.co", "edu.co", "gov.co",
            "com.pe", "net.pe", "org.pe", "edu.pe", "gob.pe",
            "com.ve", "net.ve", "org.ve", "co.ve",
            "com.uy", "com.ec", "com.py", "com.bo", "com.gt", "com.sv", "com.ni", "com.pa", "com.do", "com.cu",
            "co.cr", "com.cr", "com.hn", "com.pr", "com.jm",
            // Europe
            "com.pl", "net.pl", "org.pl", "edu.pl", "gov.pl", "waw.pl", "info.pl", "biz.pl",
            "com.ua", "org.ua", "net.ua", "kiev.ua", "in.ua", "gov.ua", "edu.ua",
            "com.ru", "net.ru", "org.ru", "msk.ru", "spb.ru",
            "com.es", "org.es", "nom.es", "gob.es", "edu.es",
            "com.pt", "org.pt", "edu.pt", "gov.pt",
            "com.gr", "org.gr", "net.gr", "edu.gr", "gov.gr",
            "com.cy", "org.cy", "net.cy", "com.mt", "org.mt", "net.mt",
            "co.at", "or.at", "ac.at", "gv.at",
            "co.hu", "org.hu", "co.rs", "org.rs", "in.rs", "co.me",
            "com.hr", "com.ro", "org.ro", "com.ba", "com.mk", "com.al", "com.by", "com.ge", "com.az", "com.kz",
            "co.im", "co.je", "co.gg", "co.ee", "com.lv", "com.ee",
            // Registrations that hand out sub-sites to many unrelated owners
            "github.io", "gitlab.io", "blogspot.com", "herokuapp.com", "pages.dev", "workers.dev",
            "netlify.app", "vercel.app", "web.app", "firebaseapp.com", "appspot.com", "azurewebsites.net",
            "onrender.com", "fly.dev", "glitch.me", "repl.co", "wixsite.com", "weebly.com",
            "myshopify.com", "cloudfront.net", "ngrok.io", "ngrok-free.app",
            "now.sh", "surge.sh", "neocities.org", "itch.io", "bitbucket.io", "readthedocs.io", "gitbook.io",
            "notion.site", "carrd.co", "webflow.io", "framer.app", "framer.website", "000webhostapp.com"
        )

        /**
         * Reads a blocklist: one host per line, `#` starts a comment (whole line or after the host), blank lines are
         * skipped. Hosts are lower-cased; a leading `*.` or `.` and a trailing `.` are dropped; lines in hosts-file
         * style (`0.0.0.0 example.com`) are accepted; anything that is not a plain dotted host is ignored.
         * The stream is read to the end and closed.
         */
        fun load(input: InputStream): Shield {
            val hosts = HashSet<String>(1024)
            val reader = BufferedReader(InputStreamReader(input, StandardCharsets.UTF_8))
            reader.use { r ->
                while (true) {
                    val raw = r.readLine() ?: break
                    val host = parseLine(raw)
                    if (host != null) hosts.add(host)
                }
            }
            return Shield(hosts)
        }

        /** The host on one blocklist line, or null for comments, blanks and garbage. */
        fun parseLine(raw: String): String? {
            var line = raw
            val hash = line.indexOf('#')
            if (hash >= 0) line = line.substring(0, hash)
            line = line.trim()
            if (line.isEmpty()) return null
            val parts = line.split(' ', '\t').filter { it.isNotEmpty() }
            var token: String
            if (parts.size == 1) {
                token = parts[0]
            } else if (parts.size == 2 && (parts[0] == "0.0.0.0" || parts[0] == "127.0.0.1")) {
                token = parts[1]
            } else {
                return null
            }
            token = token.lowercase(Locale.ROOT)
            if (token.startsWith("*.")) token = token.substring(2)
            while (token.startsWith(".")) token = token.substring(1)
            while (token.endsWith(".")) token = token.substring(0, token.length - 1)
            if (!isPlainHost(token)) return null
            return token
        }

        private fun isPlainHost(h: String): Boolean {
            if (h.isEmpty() || h.length > 253 || h.indexOf('.') < 0) return false
            var labelLen = 0
            var prev = '.'
            for (c in h) {
                if (c == '.') {
                    if (labelLen == 0 || prev == '-') return false
                    labelLen = 0
                } else {
                    val ok = (c in 'a'..'z') || (c in '0'..'9') || c == '-'
                    if (!ok) return false
                    if (labelLen == 0 && c == '-') return false
                    labelLen++
                    if (labelLen > 63) return false
                }
                prev = c
            }
            return labelLen > 0 && prev != '-'
        }

        /**
         * `https://` version of a plain `http://` URL, or null when it should stay as it is: not http, a host that
         * cannot have a certificate (localhost, `.local`, `.lan`, `.internal`, `.onion`, IPv4/IPv6 literals,
         * single-label names) or a non-default port (only `:80` is dropped on the way).
         */
        fun upgradeToHttps(url: String): String? {
            if (url.length < 8 || !url.regionMatches(0, "http://", 0, 7, ignoreCase = true)) return null
            var authEnd = url.length
            for (i in 7 until url.length) {
                val c = url[i]
                if (c == '/' || c == '?' || c == '#') {
                    authEnd = i
                    break
                }
            }
            val authority = url.substring(7, authEnd)
            val at = authority.lastIndexOf('@')
            val userInfo = if (at >= 0) authority.substring(0, at + 1) else ""
            val hostPort = if (at >= 0) authority.substring(at + 1) else authority
            if (hostPort.isEmpty() || hostPort[0] == '[') return null
            val colon = hostPort.lastIndexOf(':')
            val host: String
            if (colon >= 0) {
                val port = hostPort.substring(colon + 1)
                if (port.isNotEmpty() && port != "80") return null
                host = hostPort.substring(0, colon)
            } else {
                host = hostPort
            }
            if (!canHaveCertificate(host)) return null
            return "https://" + userInfo + host + url.substring(authEnd)
        }

        private fun canHaveCertificate(rawHost: String): Boolean {
            var host = rawHost.lowercase(Locale.ROOT)
            while (host.endsWith(".")) host = host.substring(0, host.length - 1)
            if (host.isEmpty() || host.indexOf('.') < 0) return false
            if (host == "localhost" || host.endsWith(".localhost")) return false
            if (host.endsWith(".local") || host.endsWith(".lan") || host.endsWith(".internal") ||
                host.endsWith(".localdomain") || host.endsWith(".home.arpa") || host.endsWith(".onion")
            ) return false
            val last = host[host.length - 1]
            if (last in '0'..'9') return false // IPv4 literal; no real TLD ends in a digit
            if (host.indexOf(':') >= 0) return false
            return true
        }

        /**
         * Removes advertising click ids from the query of [url]: `utm_*`, `mc_*`, fbclid, gclid, dclid, msclkid,
         * igshid, yclid (the desktop list). Other parameters keep their order and exact text, parameters without a
         * value are handled by name, an emptied query loses its `?`, and the `#fragment` is kept as it is.
         * A `?` that only appears inside the fragment is not a query and is left alone.
         */
        fun stripTrackingParams(url: String): String {
            val q = url.indexOf('?')
            if (q < 0) return url
            val firstHash = url.indexOf('#')
            if (firstHash in 0 until q) return url
            val h = if (firstHash < 0) url.length else firstHash
            val query = url.substring(q + 1, h)
            val out = StringBuilder(url.length)
            out.append(url, 0, q)
            var first = true
            var start = 0
            while (start <= query.length) {
                var amp = query.indexOf('&', start)
                if (amp < 0) amp = query.length
                if (amp > start) {
                    val part = query.substring(start, amp)
                    val eq = part.indexOf('=')
                    val key = (if (eq < 0) part else part.substring(0, eq)).lowercase(Locale.ROOT)
                    if (!isTrackingKey(key)) {
                        out.append(if (first) '?' else '&').append(part)
                        first = false
                    }
                }
                start = amp + 1
            }
            out.append(url, h, url.length)
            return out.toString()
        }

        private fun isTrackingKey(key: String): Boolean =
            key.startsWith("utm_") || key.startsWith("mc_") ||
                key == "fbclid" || key == "gclid" || key == "dclid" ||
                key == "msclkid" || key == "igshid" || key == "yclid"

        // ---- host helpers ----

        private fun normalizeHost(h: String): String {
            var end = h.length
            while (end > 0 && h[end - 1] == '.') end--
            var needsLower = false
            for (i in 0 until end) {
                val c = h[i]
                if (c in 'A'..'Z') {
                    needsLower = true
                    break
                }
            }
            if (end == h.length && !needsLower) return h
            val s = if (end == h.length) h else h.substring(0, end)
            return if (needsLower) s.lowercase(Locale.ROOT) else s
        }

        /**
         * Registrable domain ("site") of a normalised host: the last two labels, or the last three when the last two
         * are a known multi-part suffix (`a.b.co.uk` -> `b.co.uk`). IP literals and single labels come back unchanged.
         */
        internal fun registrableDomain(host: String): String {
            if (host.isEmpty()) return host
            if (host.indexOf(':') >= 0 || host[host.length - 1] in '0'..'9') return host
            val last = host.lastIndexOf('.')
            if (last <= 0) return host
            val prev = host.lastIndexOf('.', last - 1)
            if (prev < 0) return host
            val twoLabels = host.substring(prev + 1)
            if (MULTI_PART_SUFFIXES.contains(twoLabels)) {
                val prev2 = if (prev == 0) -1 else host.lastIndexOf('.', prev - 1)
                return if (prev2 < 0) host else host.substring(prev2 + 1)
            }
            return twoLabels
        }
    }
}
