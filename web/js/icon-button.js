function iconButton(symbol, label, action) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'icon-button';
  const paths = {
    '+': 'M12 5v14M5 12h14',
    '×': 'M7 7l10 10M17 7L7 17',
    '✎': 'M15 5l4 4M4 20l5-1L20 8a2.8 2.8 0 0 0-4-4L5 15z',
  };
  if (paths[symbol]) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    const size = symbol === '✎' ? '15' : '20';
    svg.setAttribute('viewBox', '0 0 24 24'); svg.setAttribute('width', size); svg.setAttribute('height', size);
    svg.setAttribute('aria-hidden', 'true'); svg.setAttribute('fill', 'none'); svg.setAttribute('stroke', 'currentColor');
    svg.setAttribute('stroke-width', '1.7'); svg.setAttribute('stroke-linejoin', 'round');
    const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
    path.setAttribute('d', paths[symbol]);
    svg.append(path); button.append(svg);
  } else button.textContent = symbol;
  button.title = label;
  button.setAttribute('aria-label', label);
  if (action) button.addEventListener('click', action);
  return button;
}
