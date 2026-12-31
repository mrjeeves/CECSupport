import { invoke, Channel } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import { canonicalTech as canonicalNodeId, store } from "../store.svelte";
import { failurePrefix, isPolicy, policyId, readIncident, type Failure, type Policy } from "./upstream/security";
import type { Envelope } from "./upstream/owner-security";
import type { OwnedMember } from "./upstream/types";

export { canonicalNodeId };
type Context = { me: string; members: OwnedMember[]; network_id?: string; is_owner?: boolean; in_fleet: boolean };
type Row = { id: string; deleted?: boolean; value: unknown; stamp: { actor: string } };
type Snapshot = { records: Row[]; protected: boolean };
const owners = ":security/owners";
const changed = "Security settings changed. Try again.";

export function fleetRole(context: Context | null, id: string) {
  const member = context?.members.find(m => canonicalNodeId(m.device) === canonicalNodeId(id));
  if (!context || !member) return null;
  if (member.role === "limited" || member.role === "owner") return member.role;
  if (member.role === "controller") return "manager";
  return context.is_owner && canonicalNodeId(context.me) === canonicalNodeId(id) ? "owner" : "member";
}

export class SecurityLibrary {
  ready = $state(false);
  error = $state("");
  policy = $state.raw<Policy | null>(null);
  ownerEnvelope = $state.raw<unknown>(null);
  incidents = $state.raw<Failure[]>([]);
  context = $state.raw<Context | null>(null);
  securityScope = $derived(this.context?.network_id?.trim() || "");
  recovery = $state(false);
  mfa = $state(false);
  message = $state("");
  private sequence = 0;
  private generation = 0;
  private timer?: ReturnType<typeof setTimeout>;
  private closed = false;

  private read(snapshot: Snapshot, context: Context) {
    const rows = snapshot.records.filter(row => !row.deleted);
    const pin = rows.find(row => row.id === policyId);
    if (pin && !isPolicy(pin.value)) throw Error("Update Critical Support to read this PIN policy.");
    const policy = pin?.value as Policy | undefined;
    const envelope = rows.find(row => row.id === owners)?.value ?? null;
    const switched = this.securityScope !== (context.network_id?.trim() || "") || this.context?.me !== context.me;
    // Stable references let AMS reject an edit when its original policy changed.
    if (switched || JSON.stringify(policy ?? null) !== JSON.stringify(this.policy)) this.policy = policy ?? null;
    if (switched || JSON.stringify(envelope) !== JSON.stringify(this.ownerEnvelope)) this.ownerEnvelope = envelope;
    if (switched) {
      this.generation++;
      this.recovery = this.mfa = false;
    }
    this.context = context;
    this.incidents = rows.flatMap(row => {
      if (!row.id.startsWith(failurePrefix)) return [];
      const report = readIncident(row.value, row.stamp.actor);
      return report && row.id.startsWith(failurePrefix + report.source + "/") ? [report] : [];
    }).sort((a,b) => b.at - a.at);
    store.fleetProtected = snapshot.protected;
    this.error = "";
    this.ready = true;
  }

  private async records(scope: string, change?: { id: string; value: unknown }) {
    return invoke<Snapshot>("security_records", { scope, change });
  }

  async refresh(contextChanged = true) {
    if (this.closed) return;
    clearTimeout(this.timer);
    const sequence = ++this.sequence;
    try {
      const context = contextChanged || !this.context ? await invoke<Context>("security_context") : this.context;
      if (sequence !== this.sequence) return;
      const scope = context.network_id?.trim() || "";
      if (this.securityScope !== scope || this.context?.me !== context.me) this.ready = false;
      const snapshot = await this.records(scope);
      if (sequence === this.sequence) this.read(snapshot, context);
    } catch {
      if (sequence !== this.sequence) return;
      this.ready = false;
      this.error = "Waiting for this device’s security settings. Reconnecting…";
      this.timer = setTimeout(() => void this.refresh(), 3000);
    }
  }

  connect() {
    this.closed = false;
    const reload = () => void this.refresh();
    const stops = [
      listen("allmystuff://backend-ready", reload),
      listen("allmystuff://owned", reload),
      listen<{ scope: string }>("allmystuff://apps", ({payload}) => {
        if (payload.scope === this.securityScope) void this.refresh(!this.ready);
      }),
    ];
    void Promise.all(stops).then(reload).catch(() => {
      this.error = "Couldn’t subscribe to security settings. Restart Critical Support.";
    });
    return () => {
      this.closed = true;
      this.generation++;
      this.sequence++;
      clearTimeout(this.timer);
      for (const stop of stops) void stop.then(fn => fn()).catch(() => {});
    };
  }

  private async write(id: string, value: unknown, scope = this.securityScope) {
    const context = this.context;
    if (!this.ready || !context || this.securityScope !== scope) throw Error(changed);
    const generation = this.generation;
    const sequence = ++this.sequence;
    const snapshot = await this.records(scope, { id, value });
    if (sequence === this.sequence) this.read(snapshot, context);
    else await this.refresh();
    if (generation !== this.generation || !this.ready || scope !== this.securityScope) throw Error(changed);
  }

  // The node announces the library change before the write returns. Check
  // the winning snapshot before offering a backup or reporting activation.
  async saveOwners(envelope: Envelope) {
    await this.write(owners, envelope);
    const saved = this.ownerEnvelope as Envelope | null;
    if (saved?.body !== envelope.body || saved.signer !== envelope.signer || saved.signature !== envelope.signature) {
      throw Error("Couldn’t confirm your Owner PIN settings. Check Security before trying again.");
    }
  }

  async savePolicy(policy: Policy | null, expected: Policy | null) {
    if (this.policy !== expected) throw Error(changed);
    await this.write(policyId, policy);
    const saved = this.policy;
    const matches = policy === null
      ? saved === null
      : saved && (Object.keys(policy) as (keyof Policy)[]).every(key => policy[key] === saved[key]);
    if (!matches) {
      throw Error("Couldn’t confirm your PIN settings. Check Security before trying again.");
    }
  }
  recordFailure(report: Failure, slot: number, scope: string) {
    return this.write(failurePrefix + report.source + "/" + slot, report, scope);
  }
  async localFailure(scope: string, source: string, slot: number) {
    if (scope !== this.securityScope || !this.ready) return null;
    const { records } = await this.records(scope);
    const row = records.find(r => !r.deleted && r.id === failurePrefix + source + "/" + slot);
    return row && row.stamp.actor === source ? readIncident(row.value, source) : null;
  }
}

export const library = new SecurityLibrary();
export function notifySecurity(notice: { approval?: boolean; [field: string]: unknown }) {
  library.message = notice.approval ? "A fleet approval is waiting for your review." : "New security activity.";
}

// Only the dedicated security page registers this channel. It is never an
// app-wide Tauri event, even when other windows share the same node.
let challenge: ((body: string) => void) | undefined;
let bundle: ((packet: unknown) => void) | undefined;
export async function onOwnerRequest(receive: (body: string) => void) {
  challenge = receive;
  return () => { challenge = undefined; };
}
export async function onBundle<T>(receive: (packet: T) => void) {
  bundle = receive as (packet: unknown) => void;
  return () => { bundle = undefined; };
}
export function connectAuthenticator(scope: string) {
  let closed = false;
  let retry: ReturnType<typeof setTimeout>;
  function connect() {
    const events = new Channel<{ disconnected?: boolean; challenge?: string }>();
    function reconnect() {
      if (closed) return;
      library.message = "Reconnecting Fleet Authenticator…";
      clearTimeout(retry);
      retry = setTimeout(connect, 3000);
    }
    events.onmessage = message => {
      if (closed) return;
      if (message.disconnected) reconnect();
      else if (message.challenge) challenge?.(message.challenge);
      else bundle?.(message);
    };
    void invoke("connect_authenticator", { scope, events }).then(() => {
      if (!closed && library.message === "Reconnecting Fleet Authenticator…") library.message = "";
    }).catch(reconnect);
  }
  connect();
  return () => { closed = true; clearTimeout(retry); };
}
