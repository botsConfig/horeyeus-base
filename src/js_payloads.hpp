#pragma once
// JavaScript injected into web pages by every port: boot script (command prompt, privacy shield, media),
// DOM tracker stripping and cookie clearing. Pure string constants, no logic.

namespace horeyeus {

// ==================== BOOT USER SCRIPT ====================
// Injected into every frame at document start:
// 1. Captures ':' outside editable elements to open bottom command prompt
// 2. Reports observed third-party resource hosts for live privacy shield
inline constexpr const char* kBootUserScript = R"JS(
(function() {
  if (window.__horeyeusBooted) return;
  window.__horeyeusBooted = true;

  window.__HOREYEUS_BROWSER__ = window.__HOREYEUS_BROWSER__ || { product: 'HOR EYE US', bridge: true };
  window.perowBridge = window.perowBridge || window.horeyeusBridge || {
    post: function(msg) {
      try {
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.horeyeus) {
          window.webkit.messageHandlers.horeyeus.postMessage(String(msg));
          return true;
        }
      } catch (_) {}
      return false;
    },
    installExtension: function(extObj) {
      return this.post('ext_install:' + JSON.stringify(extObj || {}));
    },
    installTheme: function(themePayload) {
      const body = typeof themePayload === 'string' ? themePayload : JSON.stringify(themePayload || {});
      return this.post('theme_install:' + body);
    },
    syncAccount: function(username, token, karma) {
      return this.post('account_sync:' + JSON.stringify({
        username: String(username || ''),
        token: String(token || ''),
        karma: Number(karma || 0)
      }));
    },
    signOutAccount: function() {
      return this.post('account_signout:');
    },
    getAccount: function() {
      return window.__HOREYEUS_ACCOUNT_INFO__ || { signedIn: false, username: '', karma: 0 };
    }
  };
  // Older names: extensions and cached old store pages written for earlier releases call these.
  window.horeyeusBridge = window.horeyeusBridge || window.perowBridge;
  window.prowseirBridge = window.prowseirBridge || window.horeyeusBridge;

  function isEditable(el) {
    if (!el) return false;
    const tag = (el.tagName || '').toUpperCase();
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return true;
    if (el.isContentEditable) return true;
    return false;
  }

  window.addEventListener('keydown', function(e) {
    if (window.__HOREYEUS_VIM_MODE__ && e.key === ':' && !e.ctrlKey && !e.altKey && !e.metaKey && !isEditable(e.target) && !isEditable(document.activeElement)) {
      e.preventDefault();
      e.stopPropagation();
      try {
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.horeyeus) {
          window.webkit.messageHandlers.horeyeus.postMessage('open_cmd');
        }
      } catch (_) {}
    }
  }, true);

  const sentHosts = new Set();
  function reportEntries(entries) {
    const batch = [];
    for (const entry of entries) {
      try {
        const host = new URL(entry.name, location.href).hostname.toLowerCase();
        if (host && host !== location.hostname && /^[a-z0-9.-]{1,253}$/.test(host) && !sentHosts.has(host) && sentHosts.size < 512) {
          sentHosts.add(host); batch.push(host);
          if(batch.length === 64) { send(batch); batch.length=0; }
        }
      } catch (_) {}
    }
    send(batch);
  }
  function send(batch) {
    if (!batch.length) return;
    try { window.webkit.messageHandlers.horeyeus.postMessage('resources:'+batch.join(',')); } catch (_) {}
  }
  try {
    new PerformanceObserver(list => reportEntries(list.getEntries())).observe({type:'resource',buffered:true});
  } catch (_) {
    window.addEventListener('load', () => {try {reportEntries(performance.getEntriesByType('resource'));}catch(_){}} ,{once:true});
  }

  // ==================== FULL-SCREEN VIDEO + AUTO FULL-SCREEN + SMOOTH MEDIA ====================
  if (typeof document !== 'undefined' && document && typeof document.addEventListener === 'function') {
    const MEDIA_CSS = [
      'video:fullscreen,video:-webkit-full-screen{width:100vw!important;height:100vh!important;max-width:100vw!important;max-height:100vh!important;object-fit:contain!important;background:#000!important;margin:0!important;}',
      ':fullscreen::backdrop,:-webkit-full-screen::backdrop{background:#000!important;}',
      'video.horeyeus-smooth-video{transform:translate3d(0,0,0)!important;backface-visibility:hidden!important;will-change:transform!important;}',
      'html.horeyeus-auto-fs-active,body.horeyeus-auto-fs-active{overflow:hidden!important;background:#000!important;}',
      '[data-horeyeus-auto-fs="1"]{position:fixed!important;inset:0!important;top:0!important;left:0!important;right:0!important;bottom:0!important;width:100vw!important;height:100vh!important;max-width:100vw!important;max-height:100vh!important;margin:0!important;padding:0!important;z-index:2147483646!important;background:#000!important;transform:none!important;}',
      '[data-horeyeus-auto-fs="1"] video{width:100%!important;height:100%!important;max-width:100vw!important;max-height:100vh!important;object-fit:contain!important;}',
      '[data-horeyeus-fs-ancestor="1"]{transform:none!important;filter:none!important;perspective:none!important;contain:none!important;clip-path:none!important;mask:none!important;overflow:visible!important;z-index:2147483645!important;}',
      '#horeyeus-fs-hud{position:fixed!important;top:12px!important;right:16px!important;z-index:2147483647!important;display:flex!important;align-items:center!important;gap:8px!important;padding:7px 13px!important;background:rgba(9,11,16,0.88)!important;color:#fff!important;border:1px solid #FFD400!important;font:bold 12px/1.2 monospace!important;cursor:pointer!important;opacity:0!important;pointer-events:none!important;transition:opacity 0.2s ease!important;}',
      '#horeyeus-fs-hud.visible{opacity:1!important;pointer-events:auto!important;}'
    ].join('\n');

    function ensureMediaStyle() {
      try {
        if (document.getElementById('horeyeus-media-style')) return;
        const st = document.createElement('style');
        st.id = 'horeyeus-media-style';
        st.textContent = MEDIA_CSS;
        (document.head || document.documentElement).appendChild(st);
      } catch (_) {}
    }

    const dismissedVideos = new WeakMap();
    const dismissedFrames = new WeakSet();
    const pendingTimers = new WeakMap();
    const autoFsState = { active: false, video: null, target: null, ancestors: [] };
    let lastFsVideo = null;
    let hudTimer = null;

    function getFsEl() {
      return document.fullscreenElement || document.webkitFullscreenElement || null;
    }

    function isWebPage() {
      const p = (location && location.protocol) || '';
      return p === 'http:' || p === 'https:' || p === 'file:';
    }

    function videoKey(v) {
      return (v && (v.currentSrc || v.src)) || '__nosrc__';
    }

    function findFullscreenTarget(v) {
      try {
        const container = v.closest(
          '#movie_player,.html5-video-player,.vp-player,.video-js,.plyr,.jwplayer,' +
          '[data-a-target="video-player"],[data-testid="videoPlayer"],.shaka-video-container,.fp-player,.player-container,[data-player]'
        );
        if (container && container !== document.body && container !== document.documentElement) {
          const vr = v.getBoundingClientRect();
          const cr = container.getBoundingClientRect();
          if (cr.width > 0 && cr.height > 0 && cr.height <= Math.max(vr.height * 1.6 + 120, 480)) {
            return container;
          }
        }
      } catch (_) {}
      return v;
    }

    function showFsHud() {
      try {
        let hud = document.getElementById('horeyeus-fs-hud');
        if (!hud) {
          hud = document.createElement('button');
          hud.id = 'horeyeus-fs-hud';
          hud.type = 'button';
          hud.textContent = 'EXIT FULLSCREEN [ESC]';
          hud.addEventListener('click', function(ev) {
            ev.preventDefault();
            ev.stopPropagation();
            exitMediaFullscreen(true);
          }, true);
          (document.body || document.documentElement).appendChild(hud);
        }
        hud.classList.add('visible');
        if (hudTimer) clearTimeout(hudTimer);
        hudTimer = setTimeout(function() {
          try { if (hud) hud.classList.remove('visible'); } catch (_) {}
        }, 2200);
      } catch (_) {}
    }

    function hideFsHud() {
      try {
        if (hudTimer) { clearTimeout(hudTimer); hudTimer = null; }
        const hud = document.getElementById('horeyeus-fs-hud');
        if (hud) hud.remove();
      } catch (_) {}
    }

    function triggerOverlayFullscreen(videoOrFrame, target) {
      if (!isWebPage()) return;
      ensureMediaStyle();
      try {
        if (window.top && window.top !== window) {
          window.top.postMessage({ __horeyeusAutoFsFrame: true }, '*');
          return;
        }
      } catch (_) { return; }

      if (autoFsState.active) return;
      autoFsState.active = true;
      autoFsState.video = videoOrFrame;
      autoFsState.target = target;
      autoFsState.ancestors = [];

      let p = target.parentElement;
      while (p && p !== document.body && p !== document.documentElement) {
        p.setAttribute('data-horeyeus-fs-ancestor', '1');
        autoFsState.ancestors.push(p);
        p = p.parentElement;
      }
      target.setAttribute('data-horeyeus-auto-fs', '1');
      if (document.documentElement) document.documentElement.classList.add('horeyeus-auto-fs-active');
      if (document.body) document.body.classList.add('horeyeus-auto-fs-active');
      showFsHud();
      window.perowBridge.post('media_fs:enter');
    }

    function exitMediaFullscreen(markDismissed) {
      if (markDismissed) {
        if (autoFsState.video) {
          if (autoFsState.video.tagName === 'VIDEO') dismissedVideos.set(autoFsState.video, videoKey(autoFsState.video));
          else if (autoFsState.video.tagName === 'IFRAME') dismissedFrames.add(autoFsState.video);
        }
        if (lastFsVideo && lastFsVideo.tagName === 'VIDEO') {
          dismissedVideos.set(lastFsVideo, videoKey(lastFsVideo));
        }
      }
      if (autoFsState.active) {
        try {
          if (autoFsState.target) autoFsState.target.removeAttribute('data-horeyeus-auto-fs');
          for (const a of autoFsState.ancestors) {
            try { a.removeAttribute('data-horeyeus-fs-ancestor'); } catch (_) {}
          }
          if (document.documentElement) document.documentElement.classList.remove('horeyeus-auto-fs-active');
          if (document.body) document.body.classList.remove('horeyeus-auto-fs-active');
        } catch (_) {}
        hideFsHud();
        autoFsState.active = false;
        autoFsState.video = null;
        autoFsState.target = null;
        autoFsState.ancestors = [];
        window.perowBridge.post('media_fs:exit');
      }
      const fsEl = getFsEl();
      if (fsEl) {
        try {
          const ex = document.exitFullscreen || document.webkitExitFullscreen;
          if (ex) {
            const r = ex.call(document);
            if (r && typeof r.catch === 'function') r.catch(function() {});
          }
        } catch (_) {}
      }
    }

    window.__horeyeusExitMediaFs = function() { exitMediaFullscreen(true); };

    function isAutoFullscreenCandidate(v) {
      if (window.__HOREYEUS_AUTO_FS_VIDEO__ !== true || !isWebPage()) return false;
      if (document.hidden || getFsEl() || autoFsState.active) return false;
      if (!v || v.tagName !== 'VIDEO' || !v.isConnected) return false;
      if (v.paused || v.ended || v.readyState < 2) return false;
      if (dismissedVideos.get(v) === videoKey(v)) return false;
      if (v.loop && v.muted && !v.controls) return false;
      if (Number.isFinite(v.duration) && v.duration > 0 && v.duration < 5) return false;
      const rect = v.getBoundingClientRect();
      if (rect.width < 260 || rect.height < 145) return false;
      if (rect.bottom <= 0 || rect.right <= 0 || rect.top >= (window.innerHeight || 1080) || rect.left >= (window.innerWidth || 1920)) return false;
      if (v.muted && !v.controls && rect.width < 520) return false;
      try {
        if (v.closest('ytd-video-preview,#video-preview,ytd-moving-thumbnail-renderer,[class*="hover-preview"]')) return false;
      } catch (_) {}
      return true;
    }

    function enterVideoFullscreen(v, isAuto) {
      ensureMediaStyle();
      const target = findFullscreenTarget(v);
      lastFsVideo = v;
      const req = target.requestFullscreen || target.webkitRequestFullscreen;
      if (req) {
        try {
          const res = req.call(target);
          if (res && typeof res.then === 'function') {
            res.catch(function() { if (isAuto && isAutoFullscreenCandidate(v)) triggerOverlayFullscreen(v, target); });
            return;
          }
          if (isAuto) {
            setTimeout(function() {
              if (!getFsEl() && !autoFsState.active && isAutoFullscreenCandidate(v)) {
                triggerOverlayFullscreen(v, target);
              }
            }, 130);
          }
          return;
        } catch (_) {
          if (isAuto) { triggerOverlayFullscreen(v, target); return; }
        }
      }
      if (typeof v.webkitEnterFullscreen === 'function') {
        try { v.webkitEnterFullscreen(); return; } catch (_) {}
      }
      if (isAuto) triggerOverlayFullscreen(v, target);
    }

    function enhanceSmoothVideo(v) {
      if (window.__HOREYEUS_SMOOTH_MEDIA__ === false) return;
      ensureMediaStyle();
      try {
        v.classList.add('horeyeus-smooth-video');
        if (v.preload === 'none' || v.preload === 'metadata') v.preload = 'auto';
        if (!v.hasAttribute('playsinline')) v.playsInline = true;
      } catch (_) {}
    }

    function scheduleAutoFs(v) {
      if (!v || v.tagName !== 'VIDEO') return;
      enhanceSmoothVideo(v);
      if (window.__HOREYEUS_AUTO_FS_VIDEO__ !== true || !isWebPage()) return;
      const old = pendingTimers.get(v);
      if (old) clearTimeout(old);
      pendingTimers.set(v, setTimeout(function() {
        pendingTimers.delete(v);
        if (isAutoFullscreenCandidate(v)) enterVideoFullscreen(v, true);
      }, 260));
    }

    document.addEventListener('play', function(e) {
      if (e.target && e.target.tagName === 'VIDEO') scheduleAutoFs(e.target);
    }, true);
    document.addEventListener('playing', function(e) {
      if (e.target && e.target.tagName === 'VIDEO') scheduleAutoFs(e.target);
    }, true);
    document.addEventListener('pause', function(e) {
      const v = e.target;
      if (!v || v.tagName !== 'VIDEO') return;
      try { v.classList.remove('horeyeus-smooth-video'); } catch (_) {}
      const t = pendingTimers.get(v);
      if (t) { clearTimeout(t); pendingTimers.delete(v); }
    }, true);
    document.addEventListener('ended', function(e) {
      const v = e.target;
      if (!v || v.tagName !== 'VIDEO') return;
      try { v.classList.remove('horeyeus-smooth-video'); } catch (_) {}
      const t = pendingTimers.get(v);
      if (t) { clearTimeout(t); pendingTimers.delete(v); }
      if (autoFsState.active && autoFsState.video === v && !v.loop) {
        setTimeout(function() {
          if (autoFsState.active && autoFsState.video === v && v.ended && v.paused) {
            exitMediaFullscreen(false);
          }
        }, 650);
      }
    }, true);

    const onFsChange = function() {
      const fsEl = getFsEl();
      if (fsEl && autoFsState.active) {
        try {
          if (autoFsState.target) autoFsState.target.removeAttribute('data-horeyeus-auto-fs');
          for (const a of autoFsState.ancestors) {
            try { a.removeAttribute('data-horeyeus-fs-ancestor'); } catch (_) {}
          }
          if (document.documentElement) document.documentElement.classList.remove('horeyeus-auto-fs-active');
          if (document.body) document.body.classList.remove('horeyeus-auto-fs-active');
        } catch (_) {}
        hideFsHud();
        autoFsState.active = false;
        autoFsState.video = null;
        autoFsState.target = null;
        autoFsState.ancestors = [];
      } else if (!fsEl && lastFsVideo && lastFsVideo.tagName === 'VIDEO') {
        dismissedVideos.set(lastFsVideo, videoKey(lastFsVideo));
      }
    };
    document.addEventListener('fullscreenchange', onFsChange, true);
    document.addEventListener('webkitfullscreenchange', onFsChange, true);

    document.addEventListener('dblclick', function(e) {
      if (e.defaultPrevented) return;
      const v = e.target;
      if (!v || v.tagName !== 'VIDEO' || !v.controls) return;
      if (getFsEl() || autoFsState.active) exitMediaFullscreen(true);
      else enterVideoFullscreen(v, false);
    }, false);

    window.addEventListener('keydown', function(e) {
      if (e.key === 'Escape' && autoFsState.active) {
        e.preventDefault();
        e.stopPropagation();
        exitMediaFullscreen(true);
      }
    }, true);

    window.addEventListener('mousemove', function(e) {
      if (autoFsState.active && e.clientY <= 90) showFsHud();
    }, { passive: true });

    window.addEventListener('message', function(e) {
      if (window.top !== window || !e.data || e.data.__horeyeusAutoFsFrame !== true) return;
      if (window.__HOREYEUS_AUTO_FS_VIDEO__ !== true || getFsEl() || autoFsState.active || document.hidden) return;
      const frames = document.querySelectorAll('iframe');
      for (const f of frames) {
        try {
          if (f.contentWindow === e.source && !dismissedFrames.has(f)) {
            const r = f.getBoundingClientRect();
            if (r.width >= 260 && r.height >= 145) {
              triggerOverlayFullscreen(f, f);
            }
            break;
          }
        } catch (_) {}
      }
    }, false);

    document.addEventListener('DOMContentLoaded', function() {
      if (!isWebPage()) return;
      ensureMediaStyle();
      try {
        document.querySelectorAll('video').forEach(function(v) {
          enhanceSmoothVideo(v);
          if (window.__HOREYEUS_AUTO_FS_VIDEO__ === true && !v.paused && !v.ended) scheduleAutoFs(v);
        });
      } catch (_) {}
    }, { once: true });
  }
})();
)JS";

// ==================== TRACKER AND COOKIE SCRIPTS ====================
inline constexpr const char* kStripDomTrackersScript = R"JS(
(function() {
  let removed = 0;
  const trackerRe = /(google-analytics|googletagmanager|doubleclick|googlesyndication|facebook\.net|connect\.facebook|fbq|analytics\.tiktok|ads-twitter|scorecardresearch|quantserve|hotjar|mixpanel|segment\.io|segment\.com|amplitude|fullstory|clarity\.ms|criteo|taboola|outbrain|adroll|pubmatic|rubiconproject|adnxs|openx|bat\.bing|mc\.yandex|hubspot|intercom|snapchat|pinterest\.com\/ct|branch\.io|appsflyer|braze|mouseflow|crazyegg|optimizely|newrelic|sentry)/i;
  document.querySelectorAll('script[src],iframe[src],img[src]').forEach(el => {
    const src = el.getAttribute('src') || '';
    if (trackerRe.test(src)) { el.remove(); removed++; }
  });
  const keyRe = /^(_ga|_gid|_gat|_gcl|_fbp|_fbc|_uet|_tt_|_hjid|_hjSession|_clck|_clsk|ajs_|mp_|amp_|utm_|__utm|hubspot|intercom|crto_|optimizely|FS\.|mixpanel)/i;
  for (const name of ["localStorage", "sessionStorage"]) {
    try {
      const store = window[name];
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

} // namespace horeyeus
