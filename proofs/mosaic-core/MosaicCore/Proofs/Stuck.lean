import MosaicCore.Step

namespace MosaicCore

theorem free_dead_cell_stuck (c : Config) (a : Addr) (h : c.mem a = none) :
    releaseCell c a = none := by
  simp [releaseCell, h]

theorem released_cell_is_dead (c c' : Config) (a : Addr) (h : releaseCell c a = some c') :
    c'.mem a = none := by
  unfold releaseCell at h
  cases hm : c.mem a with
  | none => simp [hm] at h
  | some v =>
    cases hg : (!conflicts (c.liveRefs none []) Mode.exclusive ⟨a, []⟩)
    · simp [hm, hg, ensure] at h
    · simp [hm, hg, ensure] at h
      subst h
      simp [Mem.set]

theorem double_free_stuck (c c' : Config) (a : Addr) (h : releaseCell c a = some c') :
    releaseCell c' a = none :=
  free_dead_cell_stuck c' a (released_cell_is_dead c c' a h)

theorem free_task_double_free_stuck (sigs : List Sig) (c c' : Config) (a : Addr) (rest : List Task)
    (hks : c.ks = Task.freeCell a :: rest) (h : step sigs c = some c') :
    step sigs { c' with ks := Task.freeCell a :: rest } = none := by
  have hr : releaseCell { c with ks := rest } a = some c' := by
    simpa [step, hks] using h
  have hd := released_cell_is_dead _ _ _ hr
  have hn := free_dead_cell_stuck { c' with ks := rest } a hd
  simpa [step] using hn

theorem reading_moved_value_stuck (sigs : List Sig) (c : Config) (later : List Var)
    (held : List (Mode × Ref)) (p : Place) (r : Ref)
    (hr : accessRef c later held Mode.shared p = some r) (hv : c.mem.read r = some Val.gone) :
    evalExpr sigs c later held (Expr.copy p) = none := by
  simp [evalExpr, hr, hv, Val.whole, ensure]

theorem moving_moved_value_stuck (sigs : List Sig) (c : Config) (later : List Var)
    (held : List (Mode × Ref)) (p : Place) (r : Ref)
    (hr : accessRef c later held Mode.exclusive p = some r) (hv : c.mem.read r = some Val.gone) :
    evalExpr sigs c later held (Expr.move p) = none := by
  simp [evalExpr, hr, hv, Val.whole, ensure]

theorem use_after_free_stuck (sigs : List Sig) (c : Config) (later : List Var)
    (held : List (Mode × Ref)) (p : Place) (r : Ref)
    (hr : accessRef c later held Mode.shared p = some r) (hv : c.mem r.addr = none) :
    evalExpr sigs c later held (Expr.copy p) = none := by
  simp [evalExpr, hr, Mem.read, hv]

theorem conflicting_access_stuck (c : Config) (later : List Var) (held : List (Mode × Ref))
    (access : Mode) (p : Place) (r : Ref) (viaRef : Bool)
    (hr : resolve c (c.liveRefs (some p.root) later ++ held) p = some (r, viaRef))
    (hc : conflicts (c.liveRefs (if viaRef then some p.root else none) later ++ held) access r =
      true) :
    accessRef c later held access p = none := by
  simp [accessRef, hr, hc, ensure]

end MosaicCore
