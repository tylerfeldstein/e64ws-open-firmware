// The control program's answers as coffee-app passes them on (../../../control/control.cpp, state() and info()).
// Only the fields the app reads are named; the rest are there all the same.

export interface Alert {
  type: string;
  uuid?: string;
  time?: string;
  acknowledged?: boolean;
}

export interface LastGrind {
  ok: boolean;
  what: string;
  motor_s: number;
  grinded_g: number;
  failed?: string;
}

export interface GrinderState {
  weight_g: number;
  stable: boolean;
  distance_um: number;
  distance_known: boolean;
  target_um: number | null;
  stored_um: number;
  moving: boolean;
  grinding: boolean;
  grind: { state: string; what: string; motor_on: boolean };
  last_grind: LastGrind | null;
  selected_recipe: number | null;
  alerts: Alert[];
  alert_urgency: number;
  dd_limits_um: [number, number];
  radio: { alive: boolean; version_no?: string };
  update: { available: string | null; state: UpdateState | null };
  [field: string]: unknown;
}

// The serial numbers only for a signed-in admin: the grinder's is the password it came with.
export interface GrinderInfo {
  grinder_sn?: string;
  hmi_sn?: string;
  grinder_type: number;
  software_version: string;
  release_notes?: string;
}

// coffee-update's state file, as the control program passes it on (the stock's FirmwareUpdateState.json form).
export interface UpdateState {
  state: string;
  progress: number;
  errorReason: string;
  timeout: number;
}

// GET /api/update: coffee-update status.
export interface UpdateStatus {
  root: string;
  other: string;
  other_version: string; // "stock" when it holds the stock system, "" when none of ours is read
  bootsystem: string;
  ustate: string;
  version: string;
  staged: string;
  state: UpdateState | null;
}

// GET /api/auth.
export interface Auth {
  password: "serial" | "own" | "none";
  signed_in: boolean;
  serial_known: boolean;
}
