#pragma once

// Portal color tokens from tabasco-beacon.it. The official SVG logo is
// rasterized and embedded so the captive portal works without internet.
constexpr char PORTAL_THEME[] =
R"html(<style>
body{margin:0;padding:16px;background:#f6f4ef;color:#1d1d1b;
font-family:system-ui,-apple-system,Arial,sans-serif}
.wrap{width:100%;min-width:0;max-width:500px;background:#fff;padding:22px;
border:1px solid #d9d6ce;border-top:4px solid #e4201e;border-radius:12px}
.wrap::before{content:"";display:block;width:min(100%,230px);height:72px;margin:0 0 16px;
background:left center / contain no-repeat url('data:image/png;base64,)html"
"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"
"RK5CYII="
R"html(')}
h1{font-size:clamp(1.25rem,5vw,1.65rem);line-height:1.2;overflow-wrap:anywhere}
h3{overflow-wrap:anywhere}
button,button.D,input[type=button],input[type=submit]{
background:#c91d1b;color:#fff;font-size:1rem;font-weight:650;min-height:44px}
button:hover,input[type=button]:hover,input[type=submit]:hover{background:#a71816}
input:not([type]),input[type=text],input[type=password],select{
border:1px solid #d9d6ce;background:#fff;color:#1d1d1b;padding:10px;font-size:16px}
:focus-visible{outline:2px solid #1d1d1b;outline-offset:3px}
a{color:#1d1d1b}a:hover{color:#a71816}
.msg.P{border-left-color:#e4201e}.msg.P h4{color:#a71816}
</style>)html";
