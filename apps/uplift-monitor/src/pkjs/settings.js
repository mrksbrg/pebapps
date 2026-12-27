// The settings page in the phone app, as a data URL so that it needs no web server.
// It never shows a saved token, only whether there is one.
module.exports = function settingsUrl(hasToken) {
  var html = '<!DOCTYPE html><html><head>' +
    '<meta name="viewport" content="width=device-width, initial-scale=1">' +
    '<title>GTA3 Uplift</title><style>' +
    'body{font:17px sans-serif;margin:24px;background:#111;color:#eee}' +
    'input,button{font:inherit;width:100%;box-sizing:border-box;padding:12px;margin:8px 0;' +
    'border:0;border-radius:6px}button{background:#5f5;color:#111;font-weight:bold}' +
    '</style></head><body><h2>GTA3 Uplift</h2><form id="f">' +
    '<label for="t">CodeScene access token</label>' +
    '<input id="t" type="password" autocomplete="off" autocapitalize="off">' +
    '<p>' + (hasToken ? 'A token is saved. Save an empty field to remove it.' :
                        'Kept on this phone and sent only to CodeScene.') + '</p>' +
    '<button>Save</button></form><script>' +
    // The emulator gives an address to return to; the phone app expects pebblejs://close.
    'var m=/[?&]return_to=([^&]*)/.exec(location.search);' +
    'var back=m?decodeURIComponent(m[1]):"pebblejs://close#";' +
    'document.getElementById("f").onsubmit=function(e){e.preventDefault();' +
    'location.href=back+encodeURIComponent(JSON.stringify(' +
    '{token:document.getElementById("t").value.trim()}))}' +
    '</script></body></html>';
  return 'data:text/html;charset=utf-8,' + encodeURIComponent(html);
};
