import MosaicCore.Proofs.ScalarInv
import MosaicCore.Proofs.DeferClean

namespace MosaicCore

def Expr.variantLike : Expr → Bool
  | .variant _ _ _ _ => true
  | _ => false

def Expr.scalarInt (E : List Var) : Expr → Bool
  | .int _ => true
  | .copy (.var y) => decide (y ∉ E)
  | .copy (.deref (.var y)) => decide (y ∉ E)
  | _ => false

def Expr.scalarTry (E : List Var) : Expr → Bool
  | .int _ => true
  | .copy (.var y) => decide (y ∉ E)
  | .copy (.deref (.var y)) => decide (y ∉ E)
  | .borrow _ (.var y) => decide (y ∉ E)
  | .borrow _ (.deref (.var y)) => decide (y ∉ E)
  | .variant left right _ payload =>
    (left == Ty.int) && (right == Ty.int) && payload.scalarInt E
  | _ => false

def Stmt.scalarTry (E : List Var) : Stmt → Bool
  | .skip => true
  | .seq first second => first.scalarTry E && second.scalarTry E
  | .letIn x init body =>
    init.scalarTry E && body.scalarTry (if init.variantLike then x :: E else E)
  | .assign (.var x) value => decide (x ∉ E) && value.scalarTry E
  | .assign (.deref (.var _)) value => value.scalarTry E
  | .tryEnum x okVar body => decide (x ∈ E) && decide (okVar ∉ E) && body.scalarTry E
  | .deferIn cleanup body =>
    cleanup.cleanupOK && cleanup.scalarTry E && body.scalarTry E
  | .errDeferIn cleanup body =>
    cleanup.cleanupOK && cleanup.scalarTry E && body.scalarTry E
  | .repeatN _ body => body.scalarTry E
  | _ => false

def localsEnumVars : List (Var × Expr) → List Var
  | [] => []
  | (x, e) :: rest =>
    if e.variantLike then x :: localsEnumVars rest else localsEnumVars rest

def localsScalarTry (E : List Var) : List (Var × Expr) → Bool
  | [] => true
  | (x, e) :: rest =>
    e.scalarTry E && localsScalarTry (if e.variantLike then x :: E else E) rest

def ScalarTryFunc (f : Func) : Prop :=
  (∀ p ∈ f.params, p.2 = Ty.int) ∧
  localsScalarTry [] f.locals = true ∧
  f.body.scalarTry (localsEnumVars f.locals) = true ∧
  f.result.scalarTry (localsEnumVars f.locals) = true

structure SInvE (σ : AState) (live : List Var) (c : Config) : Prop where
  keys : σ.map Prod.fst = c.env.map Prod.fst
  nodup : (σ.map Prod.fst).Nodup
  addrs : (c.env.map Prod.snd).Nodup
  vals : ∀ y i a, σ.lookup y = some i → c.env.lookup y = some a →
    (i.init = Init.avail ∧
      ((i.ty = Ty.int ∧ ∃ k, c.mem a = some (Val.int k)) ∨
        (i.ty = Ty.enum Ty.int Ty.int ∧
          ∃ (tag : Bool) (p : Int), c.mem a = some (Val.variant tag (Val.int p))) ∨
        ∃ (m : Mode) (r : Ref), i.ty = m.refTy ∧ c.mem a = some (m.handle r)))
    ∨ (i.init = Init.moved ∧ i.ty = Ty.enum Ty.int Ty.int ∧ c.mem a = some Val.gone)
  cover : EnvCoverT c σ live
  cells : ∀ b, (c.mem b).isSome = true ↔ b ∈ c.env.map Prod.snd
  fresh : ∀ b, c.next ≤ b → c.mem b = none

theorem SInvE.mono {σ : AState} {live live' : List Var} {c : Config} (h : SInvE σ live c)
    (hl : ∀ y ∈ live', y ∈ live) : SInvE σ live' c :=
  { h with cover := fun y hy => h.cover y (hl y hy) }

theorem SInvE.withKs {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c)
    (ks : List Task) : SInvE σ live (c.withKs ks) :=
  ⟨h.keys, h.nodup, h.addrs, h.vals, h.cover, h.cells, h.fresh⟩

theorem SInvE.keys_fresh {σ : AState} {L : List Var} {c : Config} (h : SInvE σ L c) {x : Var}
    (hx : x ∉ σ.map Prod.fst) : x ∉ c.env.map Prod.fst := by
  rw [← h.keys]
  exact hx

theorem SInvE.next_fresh {σ : AState} {L : List Var} {c : Config} (h : SInvE σ L c) :
    c.next ∉ c.env.map Prod.snd := by
  intro hm
  have := (h.cells c.next).mpr hm
  rw [h.fresh c.next (Nat.le_refl _)] at this
  simp at this

theorem SInvE.add_fresh {σ : AState} {L : List Var} {c : Config} (h : SInvE σ L c)
    {x : Var} (hx : x ∉ σ.map Prod.fst) : SInvE σ (x :: L) c := by
  refine { h with cover := ?_ }
  intro y hy a v hl hv
  simp only [List.mem_cons] at hy
  rcases hy with rfl | hy
  · have hxe := h.keys_fresh hx
    exact False.elim (hxe (key_of_lookup _ _ _ hl))
  · exact h.cover y hy a v hl hv

theorem SInvE.mono_env {σ : AState} {live live' : List Var} {c : Config} (h : SInvE σ live c)
    (hl : ∀ y ∈ live', y ∈ live ∨ y ∉ c.env.map Prod.fst) : SInvE σ live' c := by
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rcases hl y hy with hy' | hy'
  · exact h.cover y hy' a v hlk hv
  · exact absurd (key_of_lookup _ _ _ hlk) hy'

theorem SInvE.injective {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c) :
    EnvInjective c :=
  injective_of_nodup h.addrs

theorem SInvE.addr {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c) {y : Var}
    {i : VarInfo} (hl : σ.lookup y = some i) : ∃ a, c.env.lookup y = some a := by
  apply lookup_some_of_key
  rw [← h.keys]
  exact key_of_lookup _ _ _ hl

theorem SInvE.info {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c) {y : Var}
    {a : Addr} (hl : c.env.lookup y = some a) : ∃ i, σ.lookup y = some i := by
  apply lookup_some_of_key
  rw [h.keys]
  exact key_of_lookup _ _ _ hl

theorem Mode.refTy_ne_enum (m : Mode) : m.refTy ≠ Ty.enum Ty.int Ty.int := by
  cases m <;> simp [Mode.refTy]

theorem SInvE.int_cell {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c)
    {y : Var} {i : VarInfo} {a : Addr} (hy : σ.lookup y = some i)
    (ha : c.env.lookup y = some a) (hty : i.ty = Ty.int) :
    i.init = Init.avail ∧ ∃ k, c.mem a = some (Val.int k) := by
  rcases h.vals y i a hy ha with ⟨hinit, hcase⟩ | ⟨_, hmoved, _⟩
  · refine ⟨hinit, ?_⟩
    rcases hcase with ⟨_, k, hk⟩ | ⟨ht, _⟩ | ⟨m, _, ht, _⟩
    · exact ⟨k, hk⟩
    · rw [hty] at ht; cases ht
    · rw [hty] at ht; cases m <;> simp [Mode.refTy] at ht
  · rw [hty] at hmoved; cases hmoved

theorem SInvE.enum_cell {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c)
    {y : Var} {i : VarInfo} {a : Addr} (hy : σ.lookup y = some i)
    (ha : c.env.lookup y = some a) (hinit : i.init = Init.avail)
    (hty : i.ty = Ty.enum Ty.int Ty.int) :
    ∃ (tag : Bool) (p : Int), c.mem a = some (Val.variant tag (Val.int p)) := by
  rcases h.vals y i a hy ha with ⟨_, hcase⟩ | ⟨hmoved, _, _⟩
  · rcases hcase with ⟨ht, _⟩ | ⟨_, tag, p, hmem⟩ | ⟨m, _, ht, _⟩
    · rw [hty] at ht; cases ht
    · exact ⟨tag, p, hmem⟩
    · rw [hty] at ht; cases m <;> simp [Mode.refTy] at ht
  · rw [hinit] at hmoved; cases hmoved

theorem SInvE.borrow_cell {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c)
    {y : Var} {i : VarInfo} {a : Addr} {m : Mode} (hy : σ.lookup y = some i)
    (ha : c.env.lookup y = some a) (hty : i.ty = m.refTy) :
    i.init = Init.avail ∧ ∃ r : Ref, c.mem a = some (m.handle r) := by
  rcases h.vals y i a hy ha with ⟨hinit, hcase⟩ | ⟨_, hmoved, _⟩
  · refine ⟨hinit, ?_⟩
    rcases hcase with ⟨ht, _⟩ | ⟨ht, _⟩ | ⟨m', r, ht, hmem⟩
    · rw [hty] at ht; cases m <;> simp [Mode.refTy] at ht
    · rw [hty] at ht; cases m <;> simp [Mode.refTy] at ht
    · have hm : m' = m := by
        cases m <;> cases m' <;> simp_all [Mode.refTy]
      subst hm
      exact ⟨r, hmem⟩
  · rw [hty] at hmoved; cases m <;> simp [Mode.refTy] at hmoved

theorem SInvE.push {σ : AState} {L L' : List Var} {c c1 : Config} (h : SInvE σ L c) {x : Var}
    (hx : x ∉ σ.map Prod.fst) {v : Val} (entry : VarInfo) (hinit : entry.init = Init.avail)
    (hmem : c1.mem = c.mem.set c.next (some v)) (hnext : c1.next = c.next + 1)
    (henv : c1.env = (x, c.next) :: c.env)
    (hkind : (entry.ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
      (entry.ty = Ty.enum Ty.int Ty.int ∧ ∃ (tag : Bool) (p : Int), v = Val.variant tag (Val.int p)) ∨
      (∃ (m : Mode) (r : Ref), entry.ty = m.refTy ∧ v = m.handle r ∧
        CoverT c1 ((x, entry) :: σ) [(m, r)] entry.loans))
    (hL : ∀ y ∈ L', y = x ∨ y ∈ L) : SInvE ((x, entry) :: σ) L' c1 := by
  have hxe : x ∉ c.env.map Prod.fst := h.keys_fresh hx
  have hold : ∀ y a, c.env.lookup y = some a → c1.env.lookup y = some a ∧ a ≠ c.next := by
    intro y a hl
    have hy : y ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hl)
    refine ⟨by rw [henv, lookup_cons_ne x y _ _ hy]; exact hl, fun e => ?_⟩
    exact h.next_fresh (e ▸ List.mem_map.mpr ⟨(y, a), lookup_mem_pairs _ _ _ hl, rfl⟩)
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · simp [henv, h.keys]
  · simp only [List.map_cons, List.nodup_cons]
    exact ⟨hx, h.nodup⟩
  · rw [henv]
    simp only [List.map_cons, List.nodup_cons]
    exact ⟨h.next_fresh, h.addrs⟩
  · intro y i a hy hl
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at hl
      simp [List.lookup] at hy hl
      subst hy hl
      refine Or.inl ⟨hinit, ?_⟩
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨ht, tag, p, rfl⟩ | ⟨m, r, ht, rfl, _⟩
      · exact Or.inl ⟨ht, k, by simp [hmem]⟩
      · exact Or.inr (Or.inl ⟨ht, tag, p, by simp [hmem]⟩)
      · exact Or.inr (Or.inr ⟨m, r, ht, by simp [hmem]⟩)
    · rw [lookup_cons_ne x y _ _ hyx] at hy
      rw [henv, lookup_cons_ne x y _ _ hyx] at hl
      have hne := (hold y a hl).2
      rcases h.vals y i a hy hl with ⟨hav, hc⟩ | ⟨hmv, hty, hgone⟩
      · refine Or.inl ⟨hav, ?_⟩
        rcases hc with ⟨ht, k, hk⟩ | ⟨ht, tag, p, hk⟩ | ⟨m, r, ht, hk⟩
        · exact Or.inl ⟨ht, k, by simpa [hmem, hne] using hk⟩
        · exact Or.inr (Or.inl ⟨ht, tag, p, by simpa [hmem, hne] using hk⟩)
        · exact Or.inr (Or.inr ⟨m, r, ht, by simpa [hmem, hne] using hk⟩)
      · exact Or.inr ⟨hmv, hty, by simpa [hmem, hne] using hgone⟩
  · intro y hy a w hl hw
    by_cases hyx : y = x
    · subst hyx
      rw [henv] at hl
      simp [List.lookup] at hl
      subst hl
      rw [hmem] at hw
      simp at hw
      subst hw
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨ht, tag, p, rfl⟩ | ⟨m, r, ht, rfl, hc⟩
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · cases m <;> simpa [AState.loansOf, List.lookup, Val.refs, Mode.handle] using hc
    · have hyL : y ∈ L := (hL y hy).resolve_left hyx
      rw [henv, lookup_cons_ne x y _ _ hyx] at hl
      have hne := (hold y a hl).2
      rw [hmem] at hw
      simp only [Mem.set_apply, hne, ite_false] at hw
      have hc := h.cover y hyL a w hl hw
      rw [show AState.loansOf ((x, entry) :: σ) y = σ.loansOf y by
        simp [AState.loansOf, lookup_cons_ne x y _ _ hyx]]
      apply hc.of_lookup (fun z b hz => (hold z b hz).1)
      intro z j hz
      have hzx : z ≠ x := fun e => hx (e ▸ key_of_lookup _ _ _ hz)
      rw [lookup_cons_ne x z _ _ hzx]
      exact hz
  · intro b
    rw [henv, hmem]
    by_cases hb : b = c.next
    · subst hb; simp
    · simp [hb, h.cells b]
  · intro b hb
    rw [hmem]
    have : b ≠ c.next := by omega
    simp [this, h.fresh b (by omega)]

theorem SInvE.pop {σ0 : AState} {i : VarInfo} {x : Var} {a : Addr} {env0 : List (Var × Addr)}
    {L : List Var} {c c' : Config} (h : SInvE ((x, i) :: σ0) L c) (henv : c.env = (x, a) :: env0)
    (hmem : c'.mem = c.mem.set a none) (henv' : c'.env = env0) (hnext : c'.next = c.next)
    (hguard : ∀ y ∈ L, ∀ l ∈ σ0.loansOf y, l.loc.root ≠ Root.frame x) : SInvE σ0 L c' := by
  have hkeys := h.keys
  rw [henv] at hkeys
  simp only [List.map_cons, List.cons.injEq, true_and] at hkeys
  have hnd := h.nodup
  simp only [List.map_cons, List.nodup_cons] at hnd
  have had := h.addrs
  rw [henv] at had
  simp only [List.map_cons, List.nodup_cons] at had
  have hxe : x ∉ env0.map Prod.fst := by rw [← hkeys]; exact hnd.1
  have hb : ∀ y b, env0.lookup y = some b → y ≠ x ∧ b ≠ a ∧ c.env.lookup y = some b := by
    intro y b hl
    have hy : y ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hl)
    refine ⟨hy, fun e => had.1 (e ▸ List.mem_map.mpr ⟨(y, b), lookup_mem_pairs _ _ _ hl, rfl⟩), ?_⟩
    rw [henv, lookup_cons_ne x y _ _ hy]
    exact hl
  refine ⟨by rw [henv', hkeys], hnd.2, by rw [henv']; exact had.2, ?_, ?_, ?_, ?_⟩
  · intro y j b hy hl
    rw [henv'] at hl
    obtain ⟨hyx, hba, hl'⟩ := hb y b hl
    have hy' : ((x, i) :: σ0).lookup y = some j := by rw [lookup_cons_ne x y _ _ hyx]; exact hy
    rcases h.vals y j b hy' hl' with ⟨hav, hc⟩ | ⟨hmv, hty, hgone⟩
    · refine Or.inl ⟨hav, ?_⟩
      rw [hmem]
      simp only [Mem.set_apply, hba, ite_false]
      rcases hc with ⟨ht, k, hk⟩ | ⟨ht, tag, p, hk⟩ | ⟨m, r, ht, hk⟩
      · exact Or.inl ⟨ht, k, hk⟩
      · exact Or.inr (Or.inl ⟨ht, tag, p, hk⟩)
      · exact Or.inr (Or.inr ⟨m, r, ht, hk⟩)
    · refine Or.inr ⟨hmv, hty, ?_⟩
      rw [hmem]
      simp only [Mem.set_apply, hba, ite_false]
      exact hgone
  · intro y hy b w hl hw
    rw [henv'] at hl
    obtain ⟨hyx, hba, hl'⟩ := hb y b hl
    rw [hmem] at hw
    simp only [Mem.set_apply, hba, ite_false] at hw
    have hc := h.cover y hy b w hl' hw
    rw [show AState.loansOf ((x, i) :: σ0) y = σ0.loansOf y by
      simp [AState.loansOf, lookup_cons_ne x y _ _ hyx]] at hc
    intro hh hhm
    obtain ⟨hp, l, hl2, hm, z, j, hz, hlk, hj, hjt⟩ := hc hh hhm
    have hzx : z ≠ x := fun e => hguard y hy l hl2 (by rw [hz, e])
    refine ⟨hp, l, hl2, hm, z, j, hz, ?_, ?_, hjt⟩
    · rw [henv', ← lookup_cons_ne x z a env0 hzx, ← henv]
      exact hlk
    · rw [lookup_cons_ne x z i σ0 hzx] at hj
      exact hj
  · intro b
    rw [hmem, henv']
    by_cases hba : b = a
    · subst hba; simp [had.1]
    · simp only [Mem.set_apply, hba, ite_false]
      rw [h.cells b, henv]
      simp [hba]
  · intro b hb'
    rw [hmem]
    by_cases hba : b = a
    · subst hba; simp
    · simp only [Mem.set_apply, hba, ite_false]
      exact h.fresh b (by omega)

theorem SInvE.assign {σ : AState} {L : List Var} {c c' : Config} (h : SInvE σ L c) {x : Var}
    {a : Addr} {i : VarInfo} (hx : σ.lookup x = some i) (hl : c.env.lookup x = some a)
    {w : Val} (loans' : List Loan) (hmem : c'.mem = c.mem.set a (some w)) (henv : c'.env = c.env)
    (hnext : c'.next = c.next)
    (hkind : (i.ty = Ty.int ∧ ∃ k, w = Val.int k) ∨
      (i.ty = Ty.enum Ty.int Ty.int ∧ ∃ (tag : Bool) (p : Int), w = Val.variant tag (Val.int p)) ∨
      (∃ (m : Mode) (r : Ref), i.ty = m.refTy ∧ w = m.handle r ∧
        CoverT c' (σ.update x fun j => { j with init := Init.avail, loans := loans' })
          [(m, r)] loans')) :
    SInvE (σ.update x fun j => { j with init := Init.avail, loans := loans' }) L c' := by
  have hold : ∀ y b, c.env.lookup y = some b → y ≠ x → b ≠ a := by
    intro y b hy hyx e
    exact hyx (h.injective y x b hy (e ▸ hl))
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · rw [update_keys, henv]; exact h.keys
  · rw [update_keys]; exact h.nodup
  · rw [henv]; exact h.addrs
  · intro y j b hy hlk
    rw [henv] at hlk
    rw [update_lookup] at hy
    obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hy
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at hlk
      cases hlk
      simp only [ite_true] at hjj
      subst hjj
      rw [hx] at hj0
      cases hj0
      refine Or.inl ⟨rfl, ?_⟩
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨ht, tag, p, rfl⟩ | ⟨m, r, ht, rfl, _⟩
      · exact Or.inl ⟨ht, k, by simp [hmem]⟩
      · exact Or.inr (Or.inl ⟨ht, tag, p, by simp [hmem]⟩)
      · exact Or.inr (Or.inr ⟨m, r, ht, by simp [hmem]⟩)
    · simp only [hyx, ite_false] at hjj
      subst hjj
      rcases h.vals y j0 b hj0 hlk with ⟨hav, hc⟩ | ⟨hmv, hty, hgone⟩
      · refine Or.inl ⟨hav, ?_⟩
        have hne := hold y b hlk hyx
        rcases hc with ⟨ht, k, hk⟩ | ⟨ht, tag, p, hk⟩ | ⟨m, r, ht, hk⟩
        · exact Or.inl ⟨ht, k, by simpa [hmem, hne] using hk⟩
        · exact Or.inr (Or.inl ⟨ht, tag, p, by simpa [hmem, hne] using hk⟩)
        · exact Or.inr (Or.inr ⟨m, r, ht, by simpa [hmem, hne] using hk⟩)
      · refine Or.inr ⟨hmv, hty, ?_⟩
        have hne := hold y b hlk hyx
        simpa [hmem, hne] using hgone
  · intro y hy b v hlk hv
    rw [henv] at hlk
    by_cases hyx : y = x
    · subst hyx
      rw [hl] at hlk
      cases hlk
      rw [hmem] at hv
      simp at hv
      subst hv
      rw [show AState.loansOf (σ.update y fun j => { j with init := Init.avail, loans := loans' }) y
          = loans' by simp [AState.loansOf, update_lookup, hx]]
      rcases hkind with ⟨ht, k, rfl⟩ | ⟨ht, tag, p, rfl⟩ | ⟨m, r, ht, rfl, hc⟩
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · exact fun hh hhm => by simp [Val.refs] at hhm
      · cases m <;> simpa [Val.refs, Mode.handle] using hc
    · have hne := hold y b hlk hyx
      rw [hmem] at hv
      simp only [Mem.set_apply, hne, ite_false] at hv
      have hc := h.cover y hy b v hlk hv
      rw [show AState.loansOf (σ.update x fun j => { j with init := Init.avail, loans := loans' }) y
          = σ.loansOf y by simp [AState.loansOf, update_lookup, hyx]]
      apply hc.transport (fun z bb hz => by rw [henv]; exact hz)
      intro z j hz hjt
      rw [update_lookup, hz]
      by_cases hzx : z = x
      · subst hzx
        exact ⟨{ j with init := Init.avail, loans := loans' }, by simp, hjt⟩
      · exact ⟨j, by simp [hzx], hjt⟩
  · intro b
    rw [henv, hmem]
    by_cases hb : b = a
    · subst hb
      have hm : b ∈ c.env.map Prod.snd :=
        List.mem_map.mpr ⟨(x, b), lookup_mem_pairs _ _ _ hl, rfl⟩
      simp [hm]
    · simp [hb, h.cells b]
  · intro b hb
    rw [hmem]
    have hfr := h.fresh b (by omega)
    have : b ≠ a := by
      intro e
      subst e
      have := (h.cells b).mpr (List.mem_map.mpr ⟨(x, b), lookup_mem_pairs _ _ _ hl, rfl⟩)
      rw [hfr] at this
      simp at this
    simp [this, hfr]

theorem SInvE.writeInt {σ : AState} {L : List Var} {c : Config} (h : SInvE σ L c)
    {x : Var} {a : Addr} {i : VarInfo} (hx : σ.lookup x = some i)
    (ha : c.env.lookup x = some a) (ht : i.ty = Ty.int) (k : Int) :
    SInvE σ L (c.withMem (c.mem.set a (some (Val.int k)))) := by
  refine ⟨h.keys, h.nodup, h.addrs, ?_, ?_, ?_, ?_⟩
  · intro y j b hj hb
    rcases h.vals y j b hj hb with ⟨hav, hv⟩ | ⟨hmv, hty, hgone⟩
    · refine Or.inl ⟨hav, ?_⟩
      rcases hv with ⟨hty, n, hn⟩ | ⟨hty, tag, p, hn⟩ | ⟨m, r, hty, hn⟩
      · by_cases hba : b = a
        · have hyx : y = x := h.injective y x b hb (by simpa [hba] using ha)
          subst hyx
          rw [hx] at hj
          cases hj
          exact Or.inl ⟨ht, k, by simp [Config.withMem, hba]⟩
        · exact Or.inl ⟨hty, n, by simpa [Config.withMem, hba] using hn⟩
      · by_cases hba : b = a
        · have hyx : y = x := h.injective y x b hb (by simpa [hba] using ha)
          subst hyx
          rw [hx] at hj
          cases hj
          rw [hty] at ht; cases ht
        · exact Or.inr (Or.inl ⟨hty, tag, p, by simpa [Config.withMem, hba] using hn⟩)
      · by_cases hba : b = a
        · have hyx : y = x := h.injective y x b hb (by simpa [hba] using ha)
          subst hyx
          rw [hx] at hj
          cases hj
          rw [hty] at ht; cases m <;> simp [Mode.refTy] at ht
        · exact Or.inr (Or.inr ⟨m, r, hty, by simpa [Config.withMem, hba] using hn⟩)
    · have hba : b ≠ a := by
        intro e
        subst e
        have hyx : y = x := h.injective y x b hb ha
        subst hyx
        rw [hx] at hj
        cases hj
        rw [ht] at hty; cases hty
      refine Or.inr ⟨hmv, hty, by simpa [Config.withMem, hba] using hgone⟩
  · intro y hy b v hb hv
    by_cases hba : b = a
    · simp [Config.withMem, hba] at hv
      subst v
      intro ref href
      simp [Val.refs] at href
    · have hv' : c.mem b = some v := by simpa [Config.withMem, hba] using hv
      exact h.cover y hy b v hb hv'
  · intro b
    by_cases hba : b = a
    · subst b
      have hm : a ∈ c.env.map Prod.snd :=
        List.mem_map.mpr ⟨(x, a), lookup_mem_pairs _ _ _ ha, rfl⟩
      simp [Config.withMem, hm]
    · simpa [Config.withMem, hba] using h.cells b
  · intro b hb
    have hba : b ≠ a := by
      intro eq
      subst b
      have hm := (h.cells a).mpr
        (List.mem_map.mpr ⟨(x, a), lookup_mem_pairs _ _ _ ha, rfl⟩)
      rw [h.fresh a hb] at hm
      simp at hm
    simpa [Config.withMem, hba] using h.fresh b hb

theorem SInvE.withConfig {σ : AState} {L : List Var} {c c' : Config} (h : SInvE σ L c)
    (hm : c'.mem = c.mem) (hn : c'.next = c.next) (he : c'.env = c.env) : SInvE σ L c' := by
  have hcover : EnvCoverT c' σ L := by
    intro y hy a v hlk hv
    have hlk' : c.env.lookup y = some a := by rwa [he] at hlk
    have hv' : c.mem a = some v := by rwa [hm] at hv
    have hc := h.cover y hy a v hlk' hv'
    refine hc.transport (fun z b hz => by rw [he]; exact hz) ?_
    intro z j hz hjt
    exact ⟨j, hz, hjt⟩
  refine ⟨?_, h.nodup, ?_, ?_, hcover, ?_, ?_⟩
  · rw [he]; exact h.keys
  · rw [he]; exact h.addrs
  · intro y i a hy hb
    rw [he] at hb
    rcases h.vals y i a hy hb with ⟨hav, hc⟩ | ⟨hmv, hty, hgone⟩
    · refine Or.inl ⟨hav, ?_⟩
      rcases hc with ⟨ht, k, hk⟩ | ⟨ht, tag, p, hk⟩ | ⟨m, r, ht, hk⟩
      · exact Or.inl ⟨ht, k, by simpa [hm] using hk⟩
      · exact Or.inr (Or.inl ⟨ht, tag, p, by simpa [hm] using hk⟩)
      · exact Or.inr (Or.inr ⟨m, r, ht, by simpa [hm] using hk⟩)
    · refine Or.inr ⟨hmv, hty, by simpa [hm] using hgone⟩
  · intro b
    rw [hm, he]
    exact h.cells b
  · intro b hb
    rw [hm]
    exact h.fresh b (by omega)

theorem SInvE.include_int {σ : AState} {live : List Var} {c : Config} (h : SInvE σ live c)
    {x : Var} {i : VarInfo} (hx : σ.lookup x = some i) (hty : i.ty = Ty.int) :
    SInvE σ (x :: live) c := by
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rcases List.mem_cons.mp hy with hxy | hy
  · have hxl : σ.lookup y = some i := by rw [hxy]; exact hx
    obtain ⟨_, k, hk⟩ := h.int_cell hxl hlk hty
    have hvint : v = Val.int k := by rw [hv] at hk; exact Option.some.inj hk
    rw [hvint]
    exact CoverT.nil c σ _
  · exact h.cover y hy a v hlk hv

end MosaicCore
