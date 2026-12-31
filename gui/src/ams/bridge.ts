import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import { getCurrentWindow } from "@tauri-apps/api/window";
import { isTauri } from "../tauri";
import type {
  PerformanceHistory, PerformanceObservation, PerformanceAppearance, PerformanceSampling, PerformanceSamplingSnapshot,
  PerformanceTemperature, TemperatureObservation, TrafficCaptureStatus,
} from "./upstream/performance";

export { isTauri };
export type { ServiceStatus } from "../types";
export const isMobile = () => false;
export const onOwned = (cb: () => void) => listen("allmystuff://owned", cb);
export const onApps = (cb: () => void) => listen("allmystuff://apps", cb);
export const appPinStatus = () => invoke<{scope: string; configured: boolean}>("app_pin_status");
export const savePinBackup = (data: string) => invoke<boolean>("save_pin_backup", {data});
export const ownerPolicy = <T>(input: unknown) => invoke<T>("owner_policy", {input});
export const answerOwner = (answer: unknown) => invoke<void>("owner_answer", {answer});
export const fleetMfaDisable = (code: string) => invoke<void>("fleet_mfa_disable", {code});
export const sendBundle = (scope: string, peer: string, packet: unknown) =>
  invoke<void>("app_bundle_send", {scope, peer, packet});
export const meshIdentity = async () => {
  const { me } = await invoke<{me:string}>("security_context");
  return { pubkey: me, device_id: me, label: "" };
};
export async function setWindowTitle(title: string) {
  if (!isTauri()) return;
  try {
    await getCurrentWindow().setTitle(title);
    window.dispatchEvent(new CustomEvent("allmystuff:window-title", { detail: title }));
  } catch (error) {
    console.warn("Could not set window title", error);
  }
}
export const openExternal = (url: string) => invoke<void>("open_toolbox_reference", { url });
export const openPerformanceWindow = () => invoke<void>("open_performance_window");
export const resizePerformanceWindow = (compact: boolean) => invoke<void>("resize_performance_window", { compact });
export const setPerformanceForeground = (foreground: boolean, observedAt?: number) =>
  invoke<void>("set_performance_foreground", { foreground, observedAt });
export const performanceHistory = () => invoke<PerformanceHistory>("performance_history");
export const performanceTemperatures = (refreshCpu = false) =>
  invoke<PerformanceTemperature[]>("performance_temperatures", { refreshCpu });
export const loadPerformanceSettings = () => invoke<PerformanceAppearance>("performance_settings");
export const setPerformanceSettings = (settings: PerformanceAppearance) =>
  invoke<PerformanceAppearance>("set_performance_settings", { settings });
export const performanceSampling = (patch?: Partial<PerformanceSampling>) =>
  invoke<PerformanceSamplingSnapshot>("performance_sampling", { patch });

function event<T>(name: string, callback: (value: T) => void, target = getCurrentWindow().label) {
  return listen<T>(`allmystuff://${name}`, ({ payload }) => callback(payload), { target });
}

export const onPerformance = (_popout: boolean, callback: (reading: PerformanceObservation) => void) =>
  listen<PerformanceObservation>("allmystuff://performance-observation", ({ payload }) => callback(payload));
export const onPerformanceTemperatures = (_popout: boolean, callback: (reading: TemperatureObservation) => void) =>
  listen<TemperatureObservation>("allmystuff://performance-thermal", ({ payload }) => callback(payload));
export const onBackendReady = (callback: () => void) =>
  listen("allmystuff://backend-ready", callback);
export const onPerformanceSampling = (callback: (settings: PerformanceSamplingSnapshot) => void) =>
  listen<PerformanceSamplingSnapshot>("allmystuff://performance-sampling", ({ payload }) => callback(payload));
export const onPerformanceSettings = (callback: (settings: PerformanceAppearance) => void) =>
  listen<PerformanceAppearance>("allmystuff://performance-settings", ({ payload }) => callback(payload));
export const onPerformanceSettingsSaved = (callback: (error: string | null) => void) =>
  event("performance-settings-saved", callback);
export const onTrafficCapture = (callback: (status: TrafficCaptureStatus) => void) =>
  listen<TrafficCaptureStatus>("allmystuff://traffic-capture", ({ payload }) => callback(payload));
export const trafficCapture = (action?: "start" | "stop") => invoke<TrafficCaptureStatus>("traffic_capture", { action });
export type PerformancePawnIo = "missing" | "download" | "installed" | "restart";
export const performancePawnIo = (install = false) => invoke<PerformancePawnIo | null>("performance_pawnio", { install });
export type PerformanceDestination = "private-networking" | "performance-settings";
export const openPerformanceDestination = (destination: PerformanceDestination) =>
  invoke<void>("open_performance_destination", { destination });
export const onPerformanceDestination = (callback: (destination: PerformanceDestination) => void) =>
  event("performance-destination", callback, "main");

export interface ToolboxTool {
  id: string;
  title: string;
  description: string;
  group: "checks" | "repairs" | "desktop" | "advanced";
  open: boolean;
  elevated: boolean;
  remote_window: boolean;
  report?: boolean;
}

export interface ToolboxRun {
  run: string;
  tool: string;
  elapsed_ms?: number;
  output?: string | null;
  result: { success: boolean; output: string } | null;
}

export interface ToolboxFixAll {
  id: string;
  running: boolean;
  message: string;
  runs: string[];
}

interface ToolboxAction {
  tool: string;
  label: string;
  automatic?: boolean;
}

export interface ToolboxCheck {
  id: string;
  title: string;
  state: "passed" | "attention" | "issue" | "unknown";
  unsupported?: boolean;
  summary: string;
  checked_at: number | null;
  last_update_at?: number;
  action?: ToolboxAction;
  fix?: ToolboxAction;
  meter?: { percent: number; label: string };
  details?: Array<{ label: string; value: string; state: ToolboxCheck["state"] }>;
  graphics?: Array<{
    name: string;
    integrated: boolean | null;
    current_link_width: number | null;
    maximum_link_width: number | null;
    owns_primary_monitor: boolean;
  }>;
}

interface ToolboxEvent {
  record: number;
  log: string;
  source: string;
  id: number;
  at: number;
  message: string;
}

export interface ToolboxEventHistory {
  system: ToolboxEvent[] | null;
  reliability: ToolboxEvent[] | null;
}

type ToolboxOperation =
  | { kind: "catalog" | "health" | "cached_health" | "fix_all" | "fix_all_status" | "recent_events" }
  | { kind: "start"; tool: string }
  | { kind: "status"; run: string };

function toolbox<T>(node: string, operation: ToolboxOperation) {
  if (node !== "local") return Promise.reject(new Error("Toolbox can only open tools on this computer."));
  return invoke<T>("ams_toolbox", { operation });
}

export const toolboxCatalog = (node: string) =>
  toolbox<{ tools: ToolboxTool[]; wizard?: boolean; recent_events?: boolean; fix_all?: boolean }>(node, { kind: "catalog" });
export const toolboxHealth = (node: string) =>
  toolbox<{ checks: ToolboxCheck[]; elevated: boolean }>(node, { kind: "health" });
export const toolboxCachedHealth = () =>
  toolbox<{ checks: ToolboxCheck[] }>("local", { kind: "cached_health" });
export const toolboxFixAll = (node: string) =>
  toolbox<ToolboxFixAll>(node, { kind: "fix_all" });
export const toolboxFixAllStatus = (node: string) =>
  toolbox<ToolboxFixAll | null>(node, { kind: "fix_all_status" });
export const toolboxRecentEvents = (node: string) =>
  toolbox<ToolboxEventHistory>(node, { kind: "recent_events" });
export const toolboxStart = (node: string, tool: string) => toolbox<ToolboxRun>(node, { kind: "start", tool });
export const toolboxStatus = (node: string, run: string) => toolbox<ToolboxRun>(node, { kind: "status", run });
export const onToolboxOpened = (callback: () => void) => event("toolbox-opened", callback);
export const onToolboxHealthChanged = (callback: () => void) =>
  listen("allmystuff://toolbox-health", callback);
