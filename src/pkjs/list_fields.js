/* The settings page's Clay components for custom lists: a one-line name and a text box with a
 * file button and a status line. Clay writes settings unescaped into the page script through
 * String.replace, so both hold their value percent-encoded ("</script>" or "$&" in a list would
 * break the page); the phone decodes it (decodeText). Clay copies the components into the page with
 * toString: their functions cannot use anything outside their own bodies. */
'use strict';

/* Nothing that "encodeURIComponent" leaves can end a script or a string, or act in a replacement. */
function encodeText(text) {
  var whole = String(text).replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\uD800-\uDFFF]/g,
    function(found) { return found.length === 2 ? found : '\uFFFD'; });
  return encodeURIComponent(whole).replace(/'/g, '%27');
}

/* The text of an encoded value, or null if it is not one. */
function decodeText(value) {
  if (typeof value !== 'string') return null;
  try {
    return decodeURIComponent(value);
  } catch (error) {
    return null;
  }
}

var manipulator = {
  get: function() {
    var text = this.$manipulatorTarget[0].value.replace(
      /[\uD800-\uDBFF][\uDC00-\uDFFF]|[\uD800-\uDFFF]/g,
      function(found) { return found.length === 2 ? found : '\uFFFD'; });
    return encodeURIComponent(text).replace(/'/g, '%27');
  },
  set: function(value) {
    var text = '';
    try {
      text = decodeURIComponent(String(value));
    } catch (error) {
      text = '';
    }
    if (this.$manipulatorTarget[0].value === text) return this;
    this.$manipulatorTarget[0].value = text;
    return this.trigger('change');
  },
  show: function() {
    this.$element[0].classList.remove('hide');
    return this;
  },
  hide: function() {
    this.$element[0].classList.add('hide');
    return this;
  }
};

var nameField = {
  name: 'listname',
  template: '<div class="component component-input"><label class="tap-highlight">' +
    '<span class="label">{{{label}}}</span><span class="input">' +
    '<input data-manipulator-target type="text" maxlength="23" autocomplete="off"/>' +
    '</span></label></div>',
  manipulator: manipulator,
  defaults: {label: ''}
};

var textField = {
  name: 'listbox',
  template: '<div class="component component-listbox">' +
    '<span class="label">{{{label}}}</span>' +
    '<textarea data-manipulator-target rows="7" wrap="off" autocomplete="off" ' +
    'autocorrect="off" autocapitalize="off" spellcheck="false" ' +
    'placeholder="One object per line, such as M31"></textarea>' +
    '<button type="button" class="list-file-button">Choose file</button>' +
    '<input type="file" class="list-file" accept=".csv,.tsv,.txt,text/*"/>' +
    '<div class="description list-status"></div></div>',
  style: '.component-listbox .label{display:block;margin-bottom:0.4rem}' +
    '.component-listbox textarea{box-sizing:border-box;width:100%;background:#333;color:#fff;' +
    'border:0;border-radius:0.25rem;padding:0.5rem;font-family:monospace;font-size:0.8rem;' +
    'margin-bottom:0.6rem}' +
    '.component-listbox .list-file{display:none}' +
    '.component-listbox .list-status{white-space:pre-wrap;word-wrap:break-word;padding:0.6rem 0 0}' +
    '.component-listbox .list-status:empty{display:none}',
  manipulator: manipulator,
  defaults: {label: ''},
  initialize: function() {
    var item = this;
    var root = item.$element[0];
    var box = root.querySelector('textarea');
    var file = root.querySelector('.list-file');
    var status = root.querySelector('.list-status');
    root.querySelector('.list-file-button').addEventListener('click', function() { file.click(); });
    file.addEventListener('change', function(event) {
      event.stopPropagation();
      var chosen = file.files && file.files[0];
      if (!chosen) return;
      // Far more than 250 objects: not a list, and a box that large would stall the page.
      if (chosen.size > 100000) {
        status.textContent = 'That file is too large to be a list.';
        file.value = '';
        return;
      }
      var reader = new FileReader();
      reader.onload = function() {
        box.value = String(reader.result);
        file.value = '';
        item.trigger('change');
      };
      reader.onerror = function() {
        status.textContent = 'The file could not be read.';
        file.value = '';
      };
      reader.readAsText(chosen);
    });
  }
};

module.exports = {components: [nameField, textField], encodeText: encodeText,
                  decodeText: decodeText};
