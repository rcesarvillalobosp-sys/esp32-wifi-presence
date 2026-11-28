// Panel en vivo: lee por Web Serial las líneas JSON que el firmware envía cada segundo
// (ver docs/PROTOCOLO.md) y las dibuja. No inventa datos: sin placa conectada, no muestra nada.
//
//   {"t":…,"estado":"presencia","mov":…,"umbral_mov":…,"pres":…,"umbral_pres":…,
//    "rssi":-48,"pps":49.6,"perdidos":0,"cal":1.00,"wifi":true}
//   {"info":{"firmware","version","chip","ssid","ip","wifi"}}     (respuesta a la orden "info")

const VENTANA_MS = 180_000;
const BAUDIOS = 115200;
const COLORES = {
  mov: '#0e7c86', pres: '#d9822b', umbral: '#c0392b', rejilla: '#e1e8e6', texto: '#5b6c72',
  fondo: { presencia: '#ffe3a3', movimiento: '#ffb4a6', calibrando: '#e7ecea' },
};
const TEXTOS = {
  vacio: ['vacío', 'No se detecta a nadie en la zona entre el router y la placa.'],
  presencia: ['presencia', 'Hay alguien en la zona, aunque esté quieto.'],
  movimiento: ['movimiento', 'Alguien se está moviendo en la zona.'],
  calibrando: ['calibrando', 'Midiendo la sala vacía. No entres hasta que termine.'],
};

const $ = (id) => document.getElementById(id);
const ui = {
  estado: $('estado'), palabra: $('estado-palabra'), detalle: $('estado-detalle'),
  progreso: $('progreso'), barra: $('progreso-barra'),
  rssi: $('v-rssi'), pps: $('v-pps'), perdidos: $('v-perdidos'), red: $('v-red'), ip: $('v-ip'),
  conectar: $('b-conectar'), calibrar: $('b-calibrar'), reiniciar: $('b-reiniciar'), olvidar: $('b-olvidar'),
  conexionTexto: $('conexion-texto'), info: $('placa-info'), registro: $('registro'),
  cMov: $('c-mov'), cPres: $('c-pres'),
};

let puerto = null;
let lector = null;
let historia = [];          // {t, estado, mov, umov, pres, upres}
let ultimoDato = 0;
let cuentaAtras = null;     // texto de la cuenta atrás de la calibración
let lineasRegistro = [];

// ───────── Estado en pantalla ─────────

function mostrarEstado(clave, palabra, detalle) {
  ui.estado.dataset.estado = clave;
  ui.palabra.textContent = palabra;
  ui.detalle.textContent = detalle;
}

function aplicarDato(d) {
  ultimoDato = performance.now();
  ui.rssi.textContent = d.wifi ? d.rssi : '—';
  ui.pps.textContent = d.wifi ? d.pps.toFixed(1) : '0';
  ui.perdidos.textContent = d.perdidos;

  if (!d.wifi) {
    mostrarEstado('sin-datos', 'sin router',
      'La placa no está conectada a tu red Wi-Fi. Vuelve a pulsar «Instalar en mi ESP32» para darle la red, o revisa que sea de 2,4 GHz.');
    ui.progreso.hidden = true;
  } else {
    const [palabra, detalle] = TEXTOS[d.estado] ?? [d.estado, ''];
    const extra = d.estado === 'calibrando' && cuentaAtras && d.cal === 0 ? ` ${cuentaAtras}` : '';
    mostrarEstado(d.estado, palabra, detalle + extra);
    ui.progreso.hidden = d.estado !== 'calibrando';
    ui.barra.style.width = `${Math.round((d.cal ?? 0) * 100)}%`;
    if (d.estado !== 'calibrando') cuentaAtras = null;
  }

  const t = Date.now();
  historia.push({ t, estado: d.wifi ? d.estado : 'sin', mov: d.mov, umov: d.umbral_mov, pres: d.pres, upres: d.umbral_pres });
  historia = historia.filter((h) => t - h.t <= VENTANA_MS);
  dibujar();
}

function aplicarInfo(i) {
  ui.red.textContent = i.ssid || 'sin red';
  ui.red.title = i.ssid || '';
  ui.ip.textContent = i.ip || (i.wifi ? '' : 'sin conexión');
  ui.info.textContent = `Firmware ${i.firmware} ${i.version} en ${i.chip.toUpperCase()}.`;
}

// ───────── Gráficas ─────────

function prepararLienzo(c) {
  const dpr = window.devicePixelRatio || 1;
  const w = c.clientWidth, h = c.clientHeight;
  if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) {
    c.width = Math.round(w * dpr);
    c.height = Math.round(h * dpr);
  }
  const g = c.getContext('2d');
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, w, h);
  return { g, w, h };
}

function traza(c, valor, umbral, color, escala) {
  const { g, w, h } = prepararLienzo(c);
  const izq = 54, der = 10, arr = 8, aba = 20;
  const ancho = w - izq - der, alto = h - arr - aba;
  const ahora = Date.now();
  const x = (t) => izq + ancho * (1 - (ahora - t) / VENTANA_MS);

  g.font = '11px Archivo, system-ui, sans-serif';
  g.fillStyle = COLORES.texto;
  g.textBaseline = 'middle';

  // Eje de tiempo: una marca cada 30 s
  g.strokeStyle = COLORES.rejilla;
  g.lineWidth = 1;
  g.textAlign = 'center';
  for (let s = 0; s <= VENTANA_MS / 1000; s += 30) {
    const xx = izq + ancho * (1 - s / (VENTANA_MS / 1000));
    g.beginPath(); g.moveTo(xx, arr); g.lineTo(xx, arr + alto); g.stroke();
    g.textAlign = s === 0 ? 'right' : 'center';
    g.fillText(s === 0 ? 'ahora' : `−${s} s`, xx, h - 9);
  }

  const datos = historia.filter((p) => p.estado !== 'calibrando' && p.estado !== 'sin');
  if (historia.length === 0) {
    g.textAlign = 'center';
    g.fillText('Sin datos: conecta la placa', izq + ancho / 2, arr + alto / 2);
    return;
  }

  // Fondo según el estado, como en la figura del README
  for (let i = 0; i < historia.length; i++) {
    const p = historia[i];
    const fondo = COLORES.fondo[p.estado];
    if (!fondo) continue;
    const x0 = x(p.t - 1000), x1 = i + 1 < historia.length ? x(historia[i + 1].t) : x(p.t);
    g.fillStyle = fondo;
    g.fillRect(Math.max(izq, x0), arr, Math.max(1, x1 - Math.max(izq, x0)), alto);
  }
  if (datos.length === 0) {
    g.fillStyle = COLORES.texto;
    g.textAlign = 'center';
    g.fillText('Calibrando: las puntuaciones aparecen al terminar', izq + ancho / 2, arr + alto / 2);
    return;
  }

  // Escala vertical: incluye siempre el umbral
  const vals = datos.flatMap((p) => [valor(p), umbral(p)]).filter((v) => Number.isFinite(v) && (escala === 'lin' || v > 0));
  let lo, hi;
  if (escala === 'log') {
    lo = Math.log10(Math.min(...vals)) - 0.3;
    hi = Math.log10(Math.max(...vals)) + 0.3;
  } else {
    lo = 0;
    hi = Math.max(...vals) * 1.25 || 1;
  }
  const y = (v) => {
    const u = escala === 'log' ? (Math.log10(Math.max(v, 1e-12)) - lo) / (hi - lo) : (v - lo) / (hi - lo);
    return arr + alto * (1 - Math.min(1, Math.max(0, u)));
  };

  // Marcas verticales
  g.fillStyle = COLORES.texto;
  g.textAlign = 'right';
  const marcas = escala === 'log'
    ? Array.from({ length: Math.floor(hi) - Math.ceil(lo) + 1 }, (_, k) => 10 ** (Math.ceil(lo) + k))
    : [0, hi / 2, hi].map((v) => v);
  for (const m of marcas) {
    const yy = y(m);
    g.strokeStyle = COLORES.rejilla;
    g.beginPath(); g.moveTo(izq, yy); g.lineTo(izq + ancho, yy); g.stroke();
    g.fillText(escala === 'log' ? `1e${Math.round(Math.log10(m))}` : `${(m * 100).toFixed(1)} %`, izq - 6, yy);
  }

  // Umbral (discontinuo) y puntuación
  const linea = (f, col, discontinua, grosor) => {
    g.strokeStyle = col;
    g.lineWidth = grosor;
    g.setLineDash(discontinua ? [6, 4] : []);
    g.beginPath();
    datos.forEach((p, i) => (i ? g.lineTo(x(p.t), y(f(p))) : g.moveTo(x(p.t), y(f(p)))));
    g.stroke();
    g.setLineDash([]);
  };
  linea(umbral, COLORES.umbral, true, 1.2);
  linea(valor, color, false, 2);
}

function dibujar() {
  traza(ui.cMov, (p) => p.mov, (p) => p.umov, COLORES.mov, 'log');
  traza(ui.cPres, (p) => p.pres, (p) => p.upres, COLORES.pres, 'lin');
}

// ───────── Puerto serie ─────────

function registrar(linea) {
  lineasRegistro.push(linea);
  if (lineasRegistro.length > 300) lineasRegistro = lineasRegistro.slice(-300);
  const abajo = ui.registro.scrollTop + ui.registro.clientHeight >= ui.registro.scrollHeight - 8;
  ui.registro.textContent = lineasRegistro.join('\n');
  if (abajo) ui.registro.scrollTop = ui.registro.scrollHeight;
}

function procesarLinea(bruta) {
  const linea = bruta.replace(/\x1b\[[0-9;]*m/g, '').replace(/\r$/, '');
  if (!linea || linea.includes('IMPROV')) return;   // tramas binarias del instalador
  if (linea.startsWith('{')) {
    try {
      const d = JSON.parse(linea);
      if (d.info) return aplicarInfo(d.info);
      if ('estado' in d) return aplicarDato(d);
    } catch { /* línea cortada: se ignora */ }
  }
  if (linea.startsWith('CSI,')) return;            // volcado crudo: no se muestra
  const m = linea.match(/calibración en (\d+) s/);
  if (m) cuentaAtras = `Empieza en ${m[1]} s: sal de la habitación.`;
  registrar(linea);
}

async function leer() {
  const decodificador = new TextDecoder();
  let resto = '';
  while (puerto?.readable) {
    lector = puerto.readable.getReader();
    try {
      for (;;) {
        const { value, done } = await lector.read();
        if (done) break;
        resto += decodificador.decode(value, { stream: true });
        const partes = resto.split('\n');
        resto = partes.pop();
        if (resto.length > 4096) resto = '';
        partes.forEach(procesarLinea);
      }
    } catch (e) {
      registrar(`[panel] lectura interrumpida: ${e.message}`);
      break;
    } finally {
      lector.releaseLock();
      lector = null;
    }
  }
}

async function enviar(orden) {
  if (!puerto?.writable) return;
  const w = puerto.writable.getWriter();
  try { await w.write(new TextEncoder().encode(`${orden}\n`)); } finally { w.releaseLock(); }
}

function botones(conectado) {
  ui.conectar.textContent = conectado ? 'Desconectar' : 'Conectar con la placa';
  ui.calibrar.disabled = ui.reiniciar.disabled = ui.olvidar.disabled = !conectado;
}

async function desconectar(motivo) {
  const p = puerto;
  puerto = null;
  try { await lector?.cancel(); } catch { /* ya cerrado */ }
  try { await p?.close(); } catch { /* ya cerrado */ }
  botones(false);
  mostrarEstado('desconectado', 'sin placa', motivo || 'Conecta la placa por USB para ver lo que mide.');
  ui.progreso.hidden = true;
  ui.conexionTexto.textContent = 'Cierra antes el diálogo de instalación: el puerto USB solo lo puede usar una pestaña a la vez.';
}

async function conectar() {
  if (puerto) return desconectar();
  let p;
  try {
    p = await navigator.serial.requestPort();
  } catch {
    return; // el usuario cerró el selector
  }
  try {
    await p.open({ baudRate: BAUDIOS });
  } catch (e) {
    ui.conexionTexto.textContent = `No se pudo abrir el puerto (${e.message}). ¿Está abierto en otra pestaña, en el instalador o en un monitor serie?`;
    return;
  }
  // DTR y RTS en reposo: en muchas placas mueven EN y BOOT y dejarían el chip en reinicio.
  try { await p.setSignals({ dataTerminalReady: false, requestToSend: false }); } catch { /* no todos lo admiten */ }
  puerto = p;
  historia = [];
  botones(true);
  ui.conexionTexto.textContent = 'Conectado. Los datos llegan una vez por segundo.';
  mostrarEstado('sin-datos', 'esperando', 'Esperando la primera medida de la placa…');
  leer().then(() => { if (puerto === p) desconectar('Se perdió la conexión con la placa.'); });
  setTimeout(() => enviar('info'), 300);
}

async function reiniciarPlaca() {
  if (!puerto) return;
  await puerto.setSignals({ dataTerminalReady: false, requestToSend: true });
  await new Promise((r) => setTimeout(r, 120));
  await puerto.setSignals({ dataTerminalReady: false, requestToSend: false });
  historia = [];
  registrar('[panel] placa reiniciada');
  setTimeout(() => enviar('info'), 2500);
}

// ───────── Arranque ─────────

if (!('serial' in navigator)) {
  ui.conectar.disabled = true;
  ui.conexionTexto.textContent = 'Este navegador no puede usar el USB. Abre la página en Chrome o Edge de escritorio.';
} else {
  ui.conectar.addEventListener('click', conectar);
  ui.calibrar.addEventListener('click', () => {
    enviar('calibrar');
    cuentaAtras = 'Empieza en 10 s: sal de la habitación.';
  });
  ui.reiniciar.addEventListener('click', reiniciarPlaca);
  ui.olvidar.addEventListener('click', () => {
    if (confirm('La placa borrará la red Wi-Fi guardada y se reiniciará. Tendrás que volver a dársela con «Instalar en mi ESP32». ¿Continuar?')) enviar('olvidar-wifi');
  });
  navigator.serial.addEventListener('disconnect', (e) => {
    if (e.target === puerto) desconectar('La placa se desconectó del USB.');
  });
}

// Sin datos durante 4 s con la placa conectada: avisarlo en vez de dejar el último estado.
setInterval(() => {
  if (puerto && ultimoDato && performance.now() - ultimoDato > 4000 && ui.estado.dataset.estado !== 'sin-datos') {
    mostrarEstado('sin-datos', 'sin datos', 'La placa dejó de enviar medidas. Pulsa «Reiniciar placa» o revisa el cable.');
    ui.progreso.hidden = true;
  }
}, 1000);

window.addEventListener('resize', dibujar);
dibujar();
