/** Device rule sources for the shared device settings. */
const DeviceTools = (() => {
  let commitRule;
  let importedOutput = '';
  let importedGroups = new Map();
  let hidRules = [];
  let hidStatus = '';

  function renderLabels() {
    for (const el of document.querySelectorAll('[data-device-label]')) {
      el.textContent = I18n.t(el.dataset.deviceLabel);
    }
    for (const input of document.querySelectorAll('[data-device-input]')) {
      const label = I18n.t(input.dataset.deviceInput);
      input.setAttribute('aria-label', label);
      input.title = label;
      input.placeholder = I18n.t(input.dataset.placeholder);
    }
    const error = document.getElementById('rule-entry-error');
    if (error.textContent) error.textContent = I18n.t('device.invalid-rule');
    const add = document.querySelector('#device-rule-form button');
    add.title = I18n.t('device.confirm');
    add.setAttribute('aria-label', add.title);
    renderHid();
    ContentPage.updateCopyButtons();
  }

  function setAddRule(commit) {
    commitRule = commit;
    renderImport();
  }

  // Accept the single-line format printed by a TOML rule, including its optional node comment.
  function parseGeneratedLine(line) {
    const entry = /^\{(.*)\}\s*,?\s*(?:#\s*event\d+\s*)?$/u.exec(line.trim());
    if (!entry) return null;
    let body = entry[1].trim();
    const rule = {};
    const ids = /^vendor_id\s*=\s*0x([a-f\d]{1,4})\s*,\s*product_id\s*=\s*0x([a-f\d]{1,4})(?=\s*(?:,|$))/i.exec(body);
    if (ids) {
      rule.vendorId = parseInt(ids[1], 16);
      rule.productId = parseInt(ids[2], 16);
      body = body.slice(ids[0].length).trim().replace(/^,\s*/, '');
    }
    if (body) {
      const name = /^name\s*=\s*(".*")$/u.exec(body);
      if (!name) return null;
      try { rule.name = JSON.parse(name[1]); }
      catch { return null; }
    }
    return ConfigWriter.validDeviceRules([rule], 1) ? rule : null;
  }

  function ruleKey(rule) {
    return JSON.stringify([rule.vendorId, rule.productId, rule.name]);
  }

  function mergeRules(rules) {
    const keys = new Set(rules.map(ruleKey));
    const kept = new Set();
    return rules.filter(rule => {
      const key = ruleKey(rule);
      if (kept.has(key)) return false;
      if (rule.vendorId !== undefined && rule.name !== undefined &&
          (keys.has(ruleKey({ vendorId: rule.vendorId, productId: rule.productId })) ||
           keys.has(ruleKey({ name: rule.name })))) return false;
      kept.add(key);
      return true;
    });
  }

  function ruleIdentity(rule) {
    const identity = document.createElement('span');
    identity.className = 'hid-device-identity';
    function field(type, letter, title, value) {
      const badge = document.createElement('span');
      badge.className = 'rule-badge rule-badge-' + type;
      badge.textContent = letter;
      badge.title = title;
      if (identity.hasChildNodes()) identity.append(' ');
      identity.append(badge, ' ' + value);
    }
    if (rule.vendorId !== undefined) {
      const pair = [rule.vendorId, rule.productId].map(id => id.toString(16).padStart(4, '0')).join(':');
      field('ids', 'I', I18n.t('device.ids-badge'), pair);
    }
    if (rule.name !== undefined) field('name', 'N', I18n.t('device.name'), rule.name);
    return identity;
  }

  function candidateRow(rule) {
    const row = document.createElement('div');
    row.className = 'candidate-row';
    const identity = ruleIdentity(rule);
    const label = I18n.t('device.add-rule') + ' ' + identity.textContent;
    const button = iconButton('+', label, () => commitRule(rule));
    row.append(button, identity);
    return row;
  }

  function parseOutput(output) {
    const groups = new Map();
    const invalid = [];
    function addCandidate({ vendorId, productId, name }) {
      const ids = { vendorId, productId };
      const key = ruleKey(ids);
      if (!groups.has(key)) groups.set(key, { ids, names: new Set() });
      if (name !== undefined) groups.get(key).names.add(name);
    }

    let device = null;
    output.split(/\r?\n/).forEach((line, index) => {
      if (!line.trim()) return;
      if (line.startsWith('I:')) {
        const ids = /\bVendor=([a-f\d]{4}) Product=([a-f\d]{4})\b/i.exec(line);
        device = ids ? { vendorId: parseInt(ids[1], 16), productId: parseInt(ids[2], 16) } : null;
        if (!ids) invalid.push(index + 1);
      } else if (device && line.startsWith('N:')) {
        const name = /^N: Name="(.*)"$/.exec(line);
        if (name && name[1]) device.name = name[1];
      } else if (device && line.startsWith('H:')) {
        if (/\bevent\d+\b/.test(line) && device.name !== 'Virtual Smooth Mouse') addCandidate(device);
        device = null;
      } else {
        const rule = parseGeneratedLine(line);
        if (rule && rule.vendorId !== undefined) addCandidate(rule);
        else invalid.push(index + 1);
      }
    });
    return { groups, invalid };
  }

  function renderImport() {
    const list = document.getElementById('device-candidates');
    list.replaceChildren();
    for (const { ids, names } of importedGroups.values()) {
      const group = document.createElement('li');
      group.append(candidateRow(ids));
      if (names.size) {
        const children = document.createElement('ul');
        for (const name of names) {
          const child = document.createElement('li');
          child.append(candidateRow({ ...ids, name }));
          children.append(child);
        }
        group.append(children);
      }
      list.append(group);
    }
  }

  function initImport() {
    const dialog = document.getElementById('device-import-dialog');
    const source = document.getElementById('device-output');
    const status = document.getElementById('device-import-status');
    const apply = document.getElementById('apply-device-import');
    function validate() {
      const { groups, invalid } = parseOutput(source.value);
      apply.disabled = !groups.size;
      status.textContent = invalid.length ? I18n.t('device.invalid-lines') + ': ' + invalid.join(', ')
        : source.value.trim() && !groups.size ? I18n.t('device.no-candidates') : '';
      return groups;
    }
    document.getElementById('open-device-import').addEventListener('click', () => {
      source.value = importedOutput;
      validate();
      dialog.showModal();
    });
    source.addEventListener('input', validate);
    document.getElementById('cancel-device-import').addEventListener('click', () => dialog.close());
    apply.addEventListener('click', () => {
      const groups = validate();
      if (!groups.size) return;
      importedOutput = source.value;
      importedGroups = groups;
      renderImport();
      dialog.close();
    });
  }

  function hidDeviceRoles(device) {
    const roles = new Set();
    const visit = (collections) => {
      for (const collection of collections || []) {
        if (collection.usagePage === 0x01 && collection.usage === 0x02) roles.add('mouse');
        if (collection.usagePage === 0x01 && (collection.usage === 0x06 || collection.usage === 0x07)) {
          roles.add('keyboard');
        }
        visit(collection.children);
      }
    };
    visit(device.collections);
    return Array.from(roles);
  }

  function renderHid() {
    const list = document.getElementById('hid-candidates');
    list.replaceChildren();
    for (const rule of hidRules) {
      const row = candidateRow(rule);
      if (rule.productName) {
        const product = document.createElement('small');
        product.textContent = ' · ' + rule.productName;
        row.querySelector('.hid-device-identity').append(product);
      }
      list.append(row);
    }
    document.getElementById('hid-status').textContent = hidStatus ? I18n.t(hidStatus) : '';
  }

  function initHid() {
    const hid = navigator.hid;
    const authorize = document.getElementById('authorize-hid');
    if (!hid) {
      authorize.disabled = true;
      hidStatus = 'device.webhid-unsupported';
      renderHid();
      return;
    }
    let revision = 0;
    async function load() {
      const request = ++revision;
      try {
        const devices = await hid.getDevices();
        if (request !== revision) return;
        const groups = new Map();
        for (const device of devices) {
          const key = ruleKey(device);
          if (!groups.has(key)) groups.set(key, {
            fromWebHid: true, vendorId: device.vendorId, productId: device.productId,
            productName: device.productName, roles: [],
          });
          const rule = groups.get(key);
          rule.roles = [...new Set([...rule.roles, ...hidDeviceRoles(device)])];
        }
        hidRules = [...groups.values()];
        hidStatus = hidRules.length ? '' : 'device.hid-empty';
      } catch {
        if (request !== revision) return;
        hidStatus = 'device.selection-failed';
      }
      renderHid();
    }
    hid.addEventListener('connect', load);
    hid.addEventListener('disconnect', load);
    authorize.addEventListener('click', async () => {
      authorize.disabled = true;
      try {
        await hid.requestDevice({ filters: [] });
        await load();
      } catch (error) {
        if (error.name !== 'NotFoundError') {
          hidStatus = 'device.selection-failed';
          renderHid();
        }
      } finally {
        authorize.disabled = false;
      }
    });
    load();
  }

  function init() {
    const form = document.getElementById('device-rule-form');
    const error = document.getElementById('rule-entry-error');
    const add = iconButton('+', I18n.t('device.confirm'));
    add.type = 'submit';
    form.querySelector('.candidate-row').prepend(add);
    form.addEventListener('input', () => { error.textContent = ''; });
    form.addEventListener('submit', event => {
      event.preventDefault();
      const rule = {};
      for (const key of ['vendorId', 'productId']) {
        const raw = form.elements[key].value.trim();
        if (raw) rule[key] = /^(?:0x)?[a-f\d]{1,4}$/i.test(raw) ? parseInt(raw, 16) : NaN;
      }
      const name = form.elements.namedItem('name').value;
      if (name) rule.name = name;
      if (!ConfigWriter.validDeviceRules([rule], 1)) {
        error.textContent = I18n.t('device.invalid-rule');
      } else {
        commitRule(rule);
        form.reset();
      }
    });

    initImport();
    initHid();
    ContentPage.initCopyButtons('#device-command');
  }

  return { init, renderLabels, setAddRule, mergeRules, ruleIdentity };
})();
