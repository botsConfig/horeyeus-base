// Tests for item 09 of 2.6.4-3: a page that did not load comes back by itself (retry_page.hpp and the load error page).
// Included by tests/test_suite.cpp after the CHECK macro.
#include "../src/builtin_extra_pages.hpp"
#include "../src/retry_page.hpp"

#include <string>
#include <vector>

static int run_b3_09_tests() {
    namespace hy = horeyeus;
    namespace rp = horeyeus::retry_page;
    const auto has = [](const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; };
    hy::UserConfig cfg;
    const std::string lookup_down = "Error resolving \xE2\x80\x9C" "a.example\xE2\x80\x9D: Temporary failure in name resolution";
    const std::string unknown_name = "Error resolving 'a.example': Name or service not known";
    const auto page_for = [&](const std::string& url, const std::string& reason) { return hy::build_load_error_page_html(cfg, url, reason); };

    // ---- causes ----
    {
        const struct { std::string reason; const char* cause; } cases[] = {
            {lookup_down, "offline"},
            {"TEMPORARY FAILURE IN NAME RESOLUTION", "offline"},
            {unknown_name, "not-found"},
            {"Network is unreachable", "offline"},
            {"Connection refused", "refused"},
            {"Operation timed out", "timeout"},
            {"TLS error: certificate has expired", "certificate"},
            {"not known: there is no such PEROW page", "missing-page"},
            {"Something strange happened", "other"}};
        for (const auto& c : cases)
            CHECK(hy::classify_load_error(c.reason).cause == c.cause, "b3-09: cause of '" + c.reason + "' is " + c.cause);
        const std::string nf = hy::build_load_error_page_html(cfg, "https://gogle.com/", unknown_name, "gogle.com", "E", "https://s.example/?q=gogle.com");
        CHECK(has(nf, "This site could not be found") && has(nf, "id=\"err-guess\"") && has(nf, "id=\"err-search\""),
              "b3-09: an unknown name keeps Did you mean and the search offer");
    }

    // ---- messages in the system's language ----
    {
        const struct { const char* domain; int code; const char* message; const char* cause; } rows[] = {
            {"g-io-error-quark", 24, "Zeit\xC3\xBC" "berschreitung der Verbindung", "timeout"},
            {"g-io-error-quark", 28, "Rechner nicht gefunden", "not-found"},
            {"g-io-error-quark", 37, "Der Rechner ist nicht erreichbar", "offline"},
            {"g-io-error-quark", 38, "Das Netzwerk ist nicht erreichbar", "offline"},
            {"g-io-error-quark", 39, "Verbindungsaufbau abgelehnt", "refused"},
            {"g-resolver-error-quark", 0, "Name oder Dienst nicht bekannt", "not-found"},
            {"g-resolver-error-quark", 1, "Tempor\xC3\xA4rer Fehler bei der Namensaufl\xC3\xB6sung", "offline"},
            {"g-tls-error-quark", 0, "Unannehmbares Zertifikat", "certificate"},
            {"g-tls-error-quark", 3, "Unannehmbares Zertifikat", "certificate"},
            {"G-IO-Error-Quark", 39, "Verbindungsaufbau abgelehnt", "refused"}};
        for (const auto& r : rows) {
            const std::string out = hy::load_error_reason(r.domain, r.code, r.message);
            const std::string what = std::string(r.domain) + " " + std::to_string(r.code);
            CHECK(hy::classify_load_error(r.message).cause == "other", "b3-09: translated text alone says nothing, " + what);
            CHECK(hy::classify_load_error(out).cause == r.cause, "b3-09: translated error " + what + " is " + r.cause);
            CHECK(has(out, std::string(" (") + r.message + ")"), "b3-09: the system's message stays, " + what);
        }
        CHECK(hy::load_error_reason("g-io-error-quark", 39, "Connection refused") == "Connection refused" &&
                  hy::load_error_reason("g-io-error-quark", 38, unknown_name) == unknown_name,
              "b3-09: a message that names its cause stays as it is");
        CHECK(hy::load_error_reason("WebKitNetworkError", 39, "Etwas ging schief") == "Etwas ging schief" &&
                  hy::load_error_reason("", 0, "Etwas ging schief") == "Etwas ging schief" &&
                  hy::load_error_reason("g-io-error-quark", 1, "Etwas ging schief") == "Etwas ging schief" &&
                  hy::load_error_reason("g-resolver-error-quark", 2, "Etwas ging schief") == "Etwas ging schief",
              "b3-09: an unknown domain or code changes nothing");
    }

    // ---- the seconds ----
    {
        const std::vector<int> w = rp::waits();
        CHECK(w.size() > 4 && w[0] == 5 && w[1] == 10 && w[2] == 20 && w[3] == 40, "b3-09: the first waits are 5, 10, 20, 40");
        int total = 0;
        bool minutes = true;
        for (size_t i = 0; i < w.size(); ++i) {
            total += w[i];
            if (i >= 4) minutes = minutes && w[i] == 60;
        }
        CHECK(minutes && total <= rp::kGiveUpSeconds && total + 60 > rp::kGiveUpSeconds && rp::kGiveUpSeconds == 1800,
              "b3-09: then every 60 seconds, a fixed number of tries within 30 minutes");
    }

    // ---- what a try asks for, and who tries ----
    {
        CHECK(rp::probe_url("http://127.0.0.1:8766/") == "http://127.0.0.1:8766/favicon.ico", "b3-09: host and port are kept");
        CHECK(rp::probe_url("https://a.example/p/q?token=1#f") == "https://a.example/favicon.ico", "b3-09: nothing behind the host");
        CHECK(rp::probe_url("https://a.example?token=1") == "https://a.example/favicon.ico" &&
                  rp::probe_url("https://a.example#f") == "https://a.example/favicon.ico",
              "b3-09: a query or fragment right after the host");
        CHECK(rp::probe_url("https://me:pw@w@a.example/x") == "https://a.example/favicon.ico", "b3-09: no user name or password");
        CHECK(rp::probe_url("https://a.example\\@b.example/") == "https://a.example/favicon.ico", "b3-09: a backslash ends the host");
        CHECK(rp::probe_url("http://[::1]:80/x") == "http://[::1]:80/favicon.ico", "b3-09: IPv6");
        for (const char* u : {"", "http://", "https:///x", "http://:80/", "file:///etc/hosts", "perow://home/", "javascript:alert(1)",
                              "data:text/html,x", "ftp://a.example/", "view-source:https://a.example/"}) {
            CHECK(rp::probe_url(u).empty(), std::string("b3-09: no try for '") + u + "'");
            CHECK(!rp::may_retry("refused", u) && !rp::may_retry("offline", u), std::string("b3-09: never by itself for '") + u + "'");
            CHECK(rp::script("refused", u).empty(), std::string("b3-09: no script for '") + u + "'");
        }
        for (const char* c : {"offline", "refused"})
            CHECK(rp::may_retry(c, "http://a.example/") && rp::may_retry(c, "https://a.example/"), std::string("b3-09: tries for ") + c);
        for (const char* c : {"timeout", "certificate", "not-found", "missing-page", "other", ""})
            CHECK(!rp::may_retry(c, "https://a.example/"), std::string("b3-09: no timed try for '") + c + "'");
    }

    // ---- the script ----
    {
        const std::string s = rp::script("refused", "https://a.example:8443/path?secret=42");
        CHECK(has(s, ",probe=\"https://a.example:8443/favicon.ico\",timed=true,waits=[5,10,20,40,60,"), "b3-09: the try and the waits are in the script");
        CHECK(has(s, "fetch(probe,{mode:'no-cors',credentials:'omit',cache:'no-store',referrerPolicy:'no-referrer',redirect:'manual',"),
              "b3-09: the try sends no cookie and no referrer and follows no redirect");
        CHECK(s.find("secret=42") == s.rfind("secret=42") && has(s, "var url=\"https://a.example:8443/path?secret=42\""),
              "b3-09: the full address is only the one that is loaded afterwards");
        CHECK(has(s, "location.assign(url)") && !has(s, "location.href="), "b3-09: the page is loaded so that Back leads to the page before");
        CHECK(has(s, "history.pushState(null,'','/perow-retry');location.replace(url);"), "b3-09: an address with a fragment is really loaded");
        CHECK(has(s, "sessionStorage.setItem(KEY,") && has(s, "tries=prior.n|0;end=Math.min(end,prior.e);"),
              "b3-09: a load that fails again goes on with the same count and the same 30 minutes");
        CHECK(has(s, "8000") && has(s, "limit=1800000;"), "b3-09: a try ends after 8 seconds, all tries after 30 minutes");
        CHECK(has(s, "own=location.origin===new URL(probe).origin") && has(s, "else if(timed&&own)wait();") && has(s, "if(!own){done=true;clearTimeout(timer);load();return;}"),
              "b3-09: without the site's origin nothing is tried on a timer");
        const std::string evil = rp::script("offline", "https://a.example/?q=</script><b>\"");
        CHECK(evil.find("</script>") == evil.rfind("</script>") && has(evil, "\\u003c/script\\u003e") && !has(evil, "<b>"),
              "b3-09: the address cannot leave the script");
    }

    // ---- the page ----
    {
        const std::string page = page_for("http://127.0.0.1:8766/", "Connection refused");
        CHECK(has(page, "<div class=\"err-wait\" id=\"err-wait\" hidden>") && has(page, "<span id=\"err-wait-t\" role=\"status\">PEROW tries again by itself.</span>") &&
                  has(page, "<span id=\"err-wait-n\"></span>") && has(page, "id=\"err-stop\">Stop</button>") && has(page, ">Try again</a>"),
              "b3-09: the waiting line, Stop and Try again");
        CHECK(has(page, "data-cause=\"refused\"><div id=\"err-offline\" style=\"display:contents\" hidden>") &&
                  has(page, "<h1>You appear to be offline</h1><p>PEROW could not reach the internet.</p>"),
              "b3-09: the offline wording waits hidden in the page");
        CHECK(has(page, "for(var el=off&&off.nextElementSibling;el&&el.className!=='url';el=el.nextElementSibling)said.push(el);") &&
                  page.find("id=\"err-offline\"") < page.find("<h1>The site refused") && page.find("<h1>The site refused") < page.find("<p class=\"url\">") &&
                  page.find("id=\"err-retry\"") < page.find("id=\"err-stop\""),
              "b3-09: order of the parts");
        const std::string nf = hy::build_load_error_page_html(cfg, "https://gogle.com/", unknown_name, "gogle.com", "E", "https://s.example/?q=g");
        CHECK(nf.find("id=\"err-stop\"") < nf.find("id=\"err-search\"") && nf.find("id=\"err-search\"") < nf.find("<script>") && has(nf, ",timed=false,"),
              "b3-09: the line stands before the search offer, the script after it");
        CHECK(has(nf, "id=\"err-stop\">Stop</button></div><p><a id=\"err-search\"") && has(nf, "next=line.nextElementSibling,search=next&&next.tagName==='P'?next:null;"),
              "b3-09: the script finds the search offer right after the line");
        for (const char* r : {"Operation timed out", "TLS error: certificate", "weird"})
            CHECK(has(page_for("https://a.example/", r), ",timed=false,"), std::string("b3-09: only the offline check for ") + r);
        const std::string off = page_for("https://a.example/", lookup_down);
        CHECK(has(off, "data-cause=\"offline\"") && has(off, ",timed=true,") && !has(off, "id=\"err-offline\""),
              "b3-09: the offline page needs no second offline block");
        for (const char* u : {"file:///nowhere", "perow://notes/", "javascript:alert(1)", "data:text/html,x"}) {
            const std::string p = page_for(u, "Network is unreachable");
            CHECK(!has(p, "<script>") && !has(p, "id=\"err-wait\"") && !has(p, "id=\"err-offline\""), std::string("b3-09: nothing by itself for ") + u);
        }
        const std::string missing = page_for("https://a.example/m", "no such perow page");
        CHECK(!has(missing, "<script>") && !has(missing, "id=\"err-wait\""), "b3-09: a missing page never tries");
    }
    return 0;
}
