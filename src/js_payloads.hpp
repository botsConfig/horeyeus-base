#pragma once

namespace prowseir {

// Injected into every frame at document start:
// 1. Captures ':' outside editable elements to open bottom command prompt
// 2. Reports observed third-party resource hosts for live privacy shield
inline constexpr const char* kBootUserScript = R"JS(
(function() {
  if (window.__prowseirBooted) return;
  window.__prowseirBooted = true;

  // Expose live Prowseir browser bridge for Extensions Store, Forum & Settings
  window.__PROWSEIR_BROWSER__ = window.__PROWSEIR_BROWSER__ || { product: 'Prowseir', bridge: true };
  window.prowseirBridge = window.prowseirBridge || {
    post: function(msg) {
      try {
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.prowseir) {
          window.webkit.messageHandlers.prowseir.postMessage(String(msg));
          return true;
        }
      } catch (_) {}
      return false;
    },
    installExtension: function(extObj) {
      return this.post('ext_install:' + JSON.stringify(extObj || {}));
    }
  };

  function isEditable(el) {
    if (!el) return false;
    const tag = (el.tagName || '').toUpperCase();
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return true;
    if (el.isContentEditable) return true;
    return false;
  }

  window.addEventListener('keydown', function(e) {
    if (window.__PROWSEIR_VIM_MODE__ && e.key === ':' && !e.ctrlKey && !e.altKey && !e.metaKey && !isEditable(e.target) && !isEditable(document.activeElement)) {
      e.preventDefault();
      e.stopPropagation();
      try {
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.prowseir) {
          window.webkit.messageHandlers.prowseir.postMessage('open_cmd');
        }
      } catch (_) {}
    }
  }, true);

  function reportTrackers() {
    try {
      const hosts = new Set();
      const pageHost = location.hostname || '';
      const addUrl = (u) => {
        if (!u || typeof u !== 'string') return;
        try {
          const parsed = new URL(u, location.href);
          if (parsed.hostname && parsed.hostname !== pageHost) {
            hosts.add(parsed.hostname.toLowerCase());
          }
        } catch (_) {}
      };
      if (window.performance && performance.getEntriesByType) {
        for (const r of performance.getEntriesByType('resource')) addUrl(r.name);
      }
      document.querySelectorAll('script[src],iframe[src],img[src],link[href]').forEach(el => {
        addUrl(el.getAttribute('src') || el.getAttribute('href'));
      });
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.prowseir) {
        window.webkit.messageHandlers.prowseir.postMessage('resources:' + Array.from(hosts).join(','));
      }
    } catch (_) {}
  }

  window.addEventListener('load', () => setTimeout(reportTrackers, 600));
  setTimeout(reportTrackers, 2200);
})();
)JS";

inline constexpr const char* kStripDomTrackersScript = R"JS(
(function() {
  let removed = 0;
  const trackerRe = /(google-analytics|googletagmanager|doubleclick|googlesyndication|facebook\.net|connect\.facebook|fbq|analytics\.tiktok|ads-twitter|scorecardresearch|quantserve|hotjar|mixpanel|segment\.io|segment\.com|amplitude|fullstory|clarity\.ms|criteo|taboola|outbrain|adroll|pubmatic|rubiconproject|adnxs|openx|bat\.bing|mc\.yandex|hubspot|intercom|snapchat|pinterest\.com\/ct|branch\.io|appsflyer|braze|mouseflow|crazyegg|optimizely|newrelic|sentry)/i;
  document.querySelectorAll('script[src],iframe[src],img[src]').forEach(el => {
    const src = el.getAttribute('src') || '';
    if (trackerRe.test(src)) { el.remove(); removed++; }
  });
  const keyRe = /^(_ga|_gid|_gat|_gcl|_fbp|_fbc|_uet|_tt_|_hjid|_hjSession|_clck|_clsk|ajs_|mp_|amp_|utm_|__utm|hubspot|intercom|crto_|optimizely|FS\.|mixpanel)/i;
  for (const store of [window.localStorage, window.sessionStorage]) {
    try {
      const keys = [];
      for (let i = 0; i < store.length; i++) keys.push(store.key(i));
      for (const k of keys) {
        if (k && keyRe.test(k)) { store.removeItem(k); removed++; }
      }
    } catch (_) {}
  }
  return String(removed);
})();
)JS";

inline constexpr const char* kClearDocCookiesScript = R"JS(
(function() {
  try {
    const cookies = document.cookie.split(';');
    for (const c of cookies) {
      const eq = c.indexOf('=');
      const name = (eq > -1 ? c.slice(0, eq) : c).trim();
      if (!name) continue;
      document.cookie = name + '=;expires=Thu, 01 Jan 1970 00:00:00 GMT;path=/';
      document.cookie = name + '=;expires=Thu, 01 Jan 1970 00:00:00 GMT;path=/;domain=' + location.hostname;
    }
  } catch (_) {}
  return 'ok';
})();
)JS";

} // namespace prowseir
