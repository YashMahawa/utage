const $ = (s, r = document) => [...r.querySelectorAll(s)], still = matchMedia("(prefers-reduced-motion: reduce)").matches;
document.documentElement.classList.add("js");

// Parts of a section arrive one after another, once.
const seen = new IntersectionObserver((es) => es.filter((e) => e.isIntersecting).forEach((e, i) => { e.target.style.transitionDelay = i * 80 + "ms"; e.target.classList.add("on"); seen.unobserve(e.target); }), { rootMargin: "0px 0px -8% 0px" });
$(".in").forEach((e) => seen.observe(e));

// Films run only while they are on screen.
const roll = new IntersectionObserver((es) => es.forEach(({ target: v, isIntersecting: on }) => { if (on && !still) v.play().catch(() => {}); else v.pause(); }), { threshold: 0.2 });
$("video[data-play]").forEach((v) => roll.observe(v));
if (still) $("video[data-play], #look").forEach((v) => { v.removeAttribute("autoplay"); v.pause(); v.controls = true; });

const press = (group, on) => group.forEach((b) => b.setAttribute("aria-pressed", String(b === on)));

// The look you choose colours the page, as a cover colours the app.
const FACTS = {
  encore: "Bold words with a bounce, and colour that drifts out of the cover.",
  signature: "Lighter type and a calm hand. The words do the work.",
  stage: "Only the words, large and centred, for singing along.",
  vinyl: "The cover becomes a record and turns while the song plays.",
  night: "Thin letters and deep colour, for a dark room.",
};
const looks = document.querySelector(".looks"), names = $(".names button"), first = document.getElementById("look");
// Every look has its own clip, stacked in place, so a click only has to show it. The stills
// come with the page; the clips follow once the section is near.
const clips = Object.fromEntries(names.map((b) => {
  const l = b.dataset.l;
  if (l === "encore") return [l, first];
  const v = first.cloneNode(true);
  v.id = ""; v.autoplay = false; v.preload = "none"; v.poster = `assets/${l}.jpg`; v.querySelectorAll("source").forEach((x) => { x.src = x.getAttribute("src").replace("encore", l); });
  v.setAttribute("aria-label", `The ${b.textContent} look, filmed from the app`);
  v.classList.add("off"); first.after(v);
  return [l, v];
}));
let near = false;
const playLook = () => { for (const [l, v] of Object.entries(clips)) if (near && !still && l === looks.dataset.look) v.play().catch(() => {}); else v.pause(); };
const fetchClip = (v) => { if (v.preload !== "auto") { v.preload = "auto"; if (v.paused) v.load(); } };
new IntersectionObserver(([e]) => {
  near = e.isIntersecting; playLook();
  if (near && !navigator.connection?.saveData) Object.values(clips).slice(1).forEach(fetchClip);
}, { rootMargin: "300px 0px" }).observe(looks);
names.forEach((b) => {
  const l = b.dataset.l;
  b.addEventListener("pointerenter", () => { if (l !== "encore") fetchClip(clips[l]); });
  b.addEventListener("click", () => {
    if (looks.dataset.look === l) return;
    looks.dataset.look = l; press(names, b);
    document.getElementById("fact").textContent = FACTS[l];
    for (const [k, v] of Object.entries(clips)) { v.classList.toggle("off", k !== l); v.setAttribute("aria-hidden", String(k !== l)); }
    playLook();
  });
});

const GET = "git clone --depth 1 https://github.com/YashMahawa/utage\ncd utage && ./install.sh";
const NEED = {
  arch: "sudo pacman -S --needed base-devel cmake git sdl3 freetype2 harfbuzz fribidi fontconfig icu curl libwebp libpulse wayland wayland-protocols ffmpeg",
  fedora: "sudo dnf install gcc-c++ cmake git SDL3-devel freetype-devel harfbuzz-devel fribidi-devel fontconfig-devel libicu-devel libcurl-devel libwebp-devel pulseaudio-libs-devel systemd-devel wayland-devel wayland-protocols-devel ffmpeg-free-devel",
  ubuntu: "sudo apt install g++ cmake git pkg-config libsdl3-dev libfreetype-dev libharfbuzz-dev libfribidi-dev libfontconfig-dev libicu-dev libcurl4-openssl-dev libwebp-dev libpulse-dev libsystemd-dev libwayland-dev libwayland-bin wayland-protocols libavformat-dev libavcodec-dev libswscale-dev",
};
const cmd = document.getElementById("cmd"), copy = document.getElementById("copy"), distros = $("#distros button");
const show = (d) => (cmd.textContent = NEED[d] + "\n\n" + GET);
show("arch");
distros.forEach((b) => b.addEventListener("click", () => { press(distros, b); show(b.dataset.d); }));
copy.addEventListener("click", async () => {
  try { await navigator.clipboard.writeText(cmd.textContent); copy.textContent = "Copied"; }
  catch { getSelection().selectAllChildren(cmd); copy.textContent = "Selected, now press Ctrl+C"; }
  setTimeout(() => (copy.textContent = "Copy the commands"), 2200);
});

// Shows the visitor's own system first; without this script all three are listed.
const systems = $("#systems button"), install = document.getElementById("install");
const NAMES = { windows: "Download for Windows", mac: "Download for Mac", linux: "Install on Linux" };
const system = (s) => { install.dataset.system = s; press(systems, systems.find((b) => b.dataset.s === s)); };
systems.forEach((b) => b.addEventListener("click", () => system(b.dataset.s)));
const agent = navigator.userAgent, phone = /Android|iPhone|iPad|Mobile/.test(agent);
const mine = phone ? "" : /Windows/.test(agent) ? "windows" : /Mac/.test(agent) ? "mac" : /Linux|X11/.test(agent) ? "linux" : "";
system(mine || "windows");
if (mine) $(".get").forEach((a) => (a.textContent = NAMES[mine]));
