// Serves utage.vexlor.dev.
export default {
  async fetch(request, env) {
    const { pathname } = new URL(request.url);
    const res = await env.ASSETS.fetch(request);
    if (!pathname.endsWith(".mp4") || res.status !== 200) return res;
    // Safari only plays video from a server that answers partial requests.
    const headers = new Headers(res.headers);
    headers.set("Accept-Ranges", "bytes");
    const want = /^bytes=(\d*)-(\d*)$/.exec(request.headers.get("Range") ?? "");
    if (!want || (!want[1] && !want[2]) || request.method !== "GET") return new Response(res.body, { status: 200, headers });
    const all = await res.arrayBuffer(), size = all.byteLength;
    const from = want[1] ? +want[1] : Math.max(0, size - +want[2]);
    const to = want[1] && want[2] ? Math.min(+want[2], size - 1) : size - 1;
    if (from > to) return new Response(null, { status: 416, headers: { "Content-Range": `bytes */${size}` } });
    headers.set("Content-Range", `bytes ${from}-${to}/${size}`);
    headers.set("Content-Length", String(to - from + 1));
    return new Response(all.slice(from, to + 1), { status: 206, headers });
  },
};
