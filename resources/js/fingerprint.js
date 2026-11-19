// DMU privacy shield: farbles fingerprinting surfaces and (optionally) coarsens geolocation.
// Tokens __FP__ / __GEO__ are replaced with true/false before injection. Runs at document start, in every frame.
(() => {
  'use strict';
  if (window.__dmuShield) return;
  try { Object.defineProperty(window, '__dmuShield', { value: 1 }); } catch (e) { return; }

  const FP = __FP__;
  const GEO = __GEO__;

  const reported = new Set();
  const report = (kind) => {
    if (reported.has(kind)) return;
    reported.add(kind);
    try { console.debug('dmu-fp:' + kind); } catch (e) { /* console may be unavailable */ }
  };

  // Noise is stable within one page load (so legitimate repeated reads agree) and differs between loads.
  const seed = (crypto.getRandomValues(new Uint32Array(1))[0] | 0) || 0x1badb002;
  const hash = (x) => {
    x = Math.imul(x ^ seed, 2246822507);
    x ^= x >>> 13;
    x = Math.imul(x, 3266489909);
    return (x ^ (x >>> 16)) >>> 0;
  };
  const rename = (fn, name) => { try { Object.defineProperty(fn, 'name', { value: name }); } catch (e) { /* ignore */ } return fn; };
  const noisify = (data) => {
    for (let i = 0; i < data.length; i += 4) {
      const r = hash(i);
      if ((r & 63) === 0) data[i + ((r >>> 8) % 3)] ^= 1; // flip the low bit of one colour channel in ~1.5% of pixels
    }
  };

  if (FP) {
    // ---- canvas
    const ctxProto = window.CanvasRenderingContext2D && CanvasRenderingContext2D.prototype;
    const origGetImageData = ctxProto && ctxProto.getImageData;
    if (origGetImageData) {
      ctxProto.getImageData = rename(function getImageData(...args) {
        const image = origGetImageData.apply(this, args);
        report('canvas');
        noisify(image.data);
        return image;
      }, 'getImageData');
      const farbledCopy = (canvas) => {
        if (!canvas.width || !canvas.height || canvas.width * canvas.height > 16e6) return null;
        const copy = document.createElement('canvas');
        copy.width = canvas.width;
        copy.height = canvas.height;
        const c = copy.getContext('2d');
        if (!c) return null;
        c.drawImage(canvas, 0, 0);
        const image = origGetImageData.call(c, 0, 0, copy.width, copy.height);
        noisify(image.data);
        c.putImageData(image, 0, 0);
        return copy;
      };
      for (const name of ['toDataURL', 'toBlob']) {
        const orig = HTMLCanvasElement.prototype[name];
        if (!orig) continue;
        HTMLCanvasElement.prototype[name] = rename(function (...args) {
          report('canvas');
          let target = this;
          try { target = farbledCopy(this) || this; } catch (e) { target = this; }
          return orig.apply(target, args);
        }, name);
      }
    }

    // ---- WebGL: hide the exact GPU model
    for (const ctor of [window.WebGLRenderingContext, window.WebGL2RenderingContext]) {
      if (!ctor) continue;
      const orig = ctor.prototype.getParameter;
      ctor.prototype.getParameter = rename(function getParameter(p) {
        if (p === 37445) { report('webgl'); return 'Google Inc.'; }
        if (p === 37446) { report('webgl'); return 'ANGLE (Generic Renderer)'; }
        return orig.call(this, p);
      }, 'getParameter');
    }

    // ---- audio
    if (window.AudioBuffer) {
      const seen = new WeakSet();
      const orig = AudioBuffer.prototype.getChannelData;
      AudioBuffer.prototype.getChannelData = rename(function getChannelData(channel) {
        const data = orig.call(this, channel);
        if (!seen.has(data)) {
          seen.add(data);
          report('audio');
          for (let i = 0; i < data.length; i += 97) data[i] += ((hash(i) & 1) ? 1 : -1) * 1e-7;
        }
        return data;
      }, 'getChannelData');
    }
    if (window.AnalyserNode) {
      const orig = AnalyserNode.prototype.getFloatFrequencyData;
      AnalyserNode.prototype.getFloatFrequencyData = rename(function getFloatFrequencyData(array) {
        orig.call(this, array);
        report('audio');
        for (let i = 0; i < array.length; i++) array[i] += ((hash(i) & 1) ? 1 : -1) * 1e-4;
      }, 'getFloatFrequencyData');
    }

    // ---- coarse hardware hints shared by most devices
    const pin = (name, value) => {
      try { Object.defineProperty(Navigator.prototype, name, { get: rename(() => value, 'get ' + name), configurable: true, enumerable: true }); } catch (e) { /* ignore */ }
    };
    pin('hardwareConcurrency', 4);
    pin('deviceMemory', 8);
  }

  // ---- geolocation: ~1 km precision
  if (GEO && navigator.geolocation) {
    const geo = navigator.geolocation;
    const round = (v) => Math.round(v * 100) / 100;
    const coarse = (pos) => ({
      coords: {
        latitude: round(pos.coords.latitude), longitude: round(pos.coords.longitude),
        accuracy: Math.max(pos.coords.accuracy || 0, 1500),
        altitude: null, altitudeAccuracy: null, heading: null, speed: null,
      },
      timestamp: pos.timestamp,
    });
    for (const name of ['getCurrentPosition', 'watchPosition']) {
      const orig = geo[name].bind(geo);
      geo[name] = rename((ok, fail, options) => orig((p) => ok(coarse(p)), fail, options), name);
    }
  }
})();
