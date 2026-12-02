/**
 * Orchestrates the physics simulation and chart rendering.
 * Connects parameter changes to simulation re-runs and chart updates.
 * Always overlays default-config curves alongside current values.
 */
// eslint-disable-next-line no-unused-vars
const Visualization = (() => {
  let currentScenario = 'single';
  let currentValues = {};
  let currentValid = true;

  function init(values) {
    currentValues = values;
    renderLabels();

    let resizeTimer;
    window.addEventListener('resize', () => {
      clearTimeout(resizeTimer);
      resizeTimer = setTimeout(() => run(), 100);
    });
  }

  function update(values, valid = true) {
    currentValues = values;
    currentValid = valid;
    run();
  }

  function setScenario(name) {
    currentScenario = name;
    run();
  }

  function run() {
    const panel = document.getElementById('viz-panel');
    if (panel.hidden) return;
    panel.classList.toggle('invalid', !currentValid);
    const error = document.getElementById('simulation-error');
    error.hidden = currentValid;
    error.textContent = I18n.t('simulation.invalid');
    if (!currentValid) return;
    const scenario = Scenarios[currentScenario];
    if (!scenario) return;

    const currentOptions = buildOptions(currentValues);
    const defaultOptions = buildDefaultOptions(currentOptions.smooth_mode);

    const currentResult = PhysicsEngine.simulate(currentOptions, scenario);
    const defaultResult = PhysicsEngine.simulate(defaultOptions, scenario);

    // The engine's totalDelta resets for each new scroll. Charts summarize the
    // whole scenario, so accumulate emitted events across separate scrolls.
    for (const result of [currentResult, defaultResult]) {
      let distance = 0;
      result.timeline = result.timeline.map(point => {
        distance += point.emittedDelta;
        return { ...point, totalDelta: distance };
      });
    }
    renderCharts(currentResult.timeline, defaultResult.timeline, currentOptions.smooth_mode);
    renderSummary(currentResult.timeline, defaultResult.timeline, currentResult.truncated);
    renderTips();
  }

  function buildOptions(values) {
    return {
      wheel_passthrough: values.wheel_passthrough ?? false,
      smooth_mode: values.smooth_mode ?? 2,
      wheel_tick_distance: values.wheel_tick_distance ?? 120,
      tick_interval_microseconds: values.tick_interval_microseconds ?? 2000,
      min_deceleration: values.min_deceleration ?? 1420,
      max_deceleration: values.max_deceleration ?? 6000,
      initial_speed: values.initial_speed ?? 600,
      speed_factor: values.speed_factor ?? 40,
      speed_smooth_window_microseconds: values.speed_smooth_window_microseconds ?? 200000,
      max_speed_change_lowerbound: values.max_speed_change_lowerbound ?? 512,
      min_speed_change_upperbound: values.min_speed_change_upperbound ?? 512,
      min_speed_change_ratio: values.min_speed_change_ratio ?? 0.0625,
      max_speed_change_ratio: values.max_speed_change_ratio ?? 0.5,
      damping: values.damping ?? 3.1,
      use_reverse_scroll_braking: values.use_reverse_scroll_braking ?? true,
      max_reverse_scroll_braking_microseconds: values.max_reverse_scroll_braking_microseconds ?? 100000,
      max_reverse_scroll_braking_times: values.max_reverse_scroll_braking_times ?? 3,
      reverse_scroll_intent_window_microseconds: values.reverse_scroll_intent_window_microseconds ?? 200000,
      use_mouse_movement_braking: values.use_mouse_movement_braking ?? true,
      max_mouse_movement_distance: values.max_mouse_movement_distance ?? 30,
      mouse_movement_window_milliseconds: values.mouse_movement_window_milliseconds ?? 20,
      mouse_movement_delay_microseconds: values.mouse_movement_delay_microseconds ?? 100000,
      drag_view_activation_mode: values.drag_view_activation_mode ?? 0,
      drag_view_click_timeout_milliseconds: values.drag_view_click_timeout_milliseconds ?? 200,
      drag_view_speed: values.drag_view_speed ?? 3,
    };
  }

  function buildDefaultOptions(mode) {
    const defaults = ParamSchema.getDefaultValues();
    defaults.smooth_mode = mode;
    return buildOptions(defaults);
  }

  function renderCharts(currentTimeline, defaultTimeline, smoothMode) {
    if (currentTimeline.length === 0) return;

    const xLabel = I18n.lang() === 'zh' ? '时间 (ms)' : 'Time (ms)';
    const defaultLabel = smoothMode === 1
      ? I18n.t('chart.legend.default-distance')
      : smoothMode === 2
        ? I18n.t('chart.legend.default-hybrid')
        : I18n.t('chart.legend.default-speed');

    // Speed chart
    const speedData = currentTimeline.map(d => ({ x: d.timeMs, y: d.speed }));
    const defaultSpeedData = defaultTimeline.map(d => ({ x: d.timeMs, y: d.speed }));
    ChartRenderer.drawChart(
      document.getElementById('chart-speed'),
      speedData,
      { colorKey: 'speed', xLabel, defaultLabel },
      defaultSpeedData
    );

    // Displacement chart
    const endTime = Math.max(currentTimeline.at(-1).timeMs, defaultTimeline.at(-1)?.timeMs ?? 0, 1);
    const displacementSteps = timeline => {
      let previous = 0;
      const points = [{ x: 0, y: 0 }];
      for (const point of timeline) {
        points.push({ x: point.timeMs, y: previous }, { x: point.timeMs, y: point.totalDelta });
        previous = point.totalDelta;
      }
      points.push({ x: endTime, y: previous });
      return points;
    };
    const dispData = displacementSteps(currentTimeline);
    const defaultDispData = displacementSteps(defaultTimeline);
    ChartRenderer.drawChart(
      document.getElementById('chart-displacement'),
      dispData,
      { colorKey: 'displacement', xLabel, defaultLabel },
      defaultDispData
    );
  }

  function renderSummary(currentTimeline, defaultTimeline, truncated) {
    if (currentTimeline.length === 0) {
      document.getElementById('summary-distance').textContent = '--';
      document.getElementById('summary-duration').textContent = '--';
      document.getElementById('summary-distance-hint').style.display = 'none';
      document.getElementById('summary-truncated').style.display = 'none';
      return;
    }

    const totalDistance = Math.round(currentTimeline[currentTimeline.length - 1].totalDelta);
    const duration = currentTimeline[currentTimeline.length - 1].timeMs;
    const defaultDistance = defaultTimeline.length > 0 ? Math.round(defaultTimeline[defaultTimeline.length - 1].totalDelta) : null;
    const defaultDuration = defaultTimeline.length > 0 ? defaultTimeline[defaultTimeline.length - 1].timeMs : null;

    document.getElementById('summary-distance').textContent = formatComparison(totalDistance, defaultDistance);
    document.getElementById('summary-duration').textContent = formatComparison(duration.toFixed(0) + ' ms', defaultDuration !== null ? defaultDuration.toFixed(0) + ' ms' : null);

    // Distance hint, only for single-tick scenario.
    const hintEl = document.getElementById('summary-distance-hint');
    const smoothMode = Number(currentValues.smooth_mode ?? 2);
    const expectedDistance = smoothMode === 1 || smoothMode === 2
      ? (currentValues.wheel_tick_distance ?? 120)
      : 120;
    const distanceMismatch = smoothMode === 2
      ? totalDistance < expectedDistance
      : Math.abs(totalDistance - expectedDistance) > 0.5;
    if (currentScenario === 'single' && distanceMismatch) {
      hintEl.textContent = smoothMode === 1 || smoothMode === 2
        ? I18n.t('validation.configured-distance')
        : I18n.t('validation.native-distance');
      hintEl.style.display = 'block';
    } else {
      hintEl.style.display = 'none';
    }

    const truncEl = document.getElementById('summary-truncated');
    if (truncated) {
      truncEl.textContent = I18n.t('summary.truncated');
      truncEl.style.display = 'block';
    } else {
      truncEl.style.display = 'none';
    }
  }

  function formatComparison(current, defaultVal) {
    if (defaultVal === null || defaultVal === undefined || current === defaultVal || current == defaultVal) {
      return String(current);
    }
    return `${defaultVal} (${I18n.t('summary.default')}) -> ${current} (${I18n.t('summary.current')})`;
  }

  function renderTips() {
    if (currentValues.wheel_passthrough) {
      const tips = document.getElementById('scenario-tips');
      if (tips) tips.textContent = I18n.lang() === 'zh'
        ? '原样透传滚轮，不生成惯性。图表以 120 高精度单位表示一格物理滚轮；应用决定实际滚动距离。'
        : 'Raw wheel input, without synthetic inertia. The chart represents a physical tick as 120 high-resolution units; the application determines actual travel.';
      return;
    }
    const scenario = Scenarios[currentScenario];
    const tipsEl = document.getElementById('scenario-tips');
    if (InstantScroll.matches(currentValues)) {
      tipsEl.textContent = I18n.t('scroll.instant-tip');
      return;
    }
    if (!scenario || !scenario.tips) {
      tipsEl.textContent = '';
      return;
    }
    const lang = I18n.lang();
    const smoothMode = Number(currentValues.smooth_mode ?? 2);
    const modeKey = smoothMode === 1 ? 'distance' : smoothMode === 2 ? 'hybrid' : 'speed';
    const modeTips = scenario.tips[modeKey] || scenario.tips;
    const tipText = lang === 'zh' ? (modeTips.zh || modeTips.en) : (modeTips.en || modeTips.zh);
    if (!tipText) {
      tipsEl.innerHTML = '';
      return;
    }
    tipsEl.innerHTML = '<strong>' + I18n.t('tips.label') + '</strong> ' + tipText;
  }

  function renderLabels() {
    document.querySelector('.viz-panel h2').textContent = I18n.t('scenario.title');
    document.querySelectorAll('.chart-label').forEach((el, i) => {
      const keys = ['chart.speed', 'chart.displacement'];
      if (keys[i]) el.textContent = I18n.t(keys[i]);
    });
    document.querySelectorAll('.summary-label').forEach((el, i) => {
      const keys = ['summary.distance', 'summary.duration'];
      if (keys[i]) el.textContent = I18n.t(keys[i]);
    });
    document.querySelectorAll('.scenario-btn').forEach(btn => {
      const key = 'scenario.' + btn.dataset.scenario;
      btn.textContent = I18n.t(key);
    });
    renderTips();
    run();
  }

  return { init, update, setScenario, renderLabels };
})();
