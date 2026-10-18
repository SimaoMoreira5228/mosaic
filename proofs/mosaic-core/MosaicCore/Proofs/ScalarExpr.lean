import MosaicCore.Proofs.DerefAccess

namespace MosaicCore

def SVal (c : Config) (σ : AState) (ty : Ty) (loans : List Loan) (v : Val) : Prop :=
  (ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
    ∃ (m : Mode) (r : Ref), ty = m.refTy ∧ v = m.handle r ∧ CoverT c σ [(m, r)] loans

structure ScalarEval (sigs : List Sig) (σ : AState) (c : Config) (later : List Var) (e : Expr)
    (t : Typed) : Prop where
  state : t.state = σ
  value : ∃ v, evalExpr sigs c later [] e = some ⟨v, c.mem, c.next, []⟩ ∧
    SVal c σ t.ty t.loans v

theorem except_map_ok {ε α β : Type} (f : α → β) (x : Except ε α) (b : β) :
    (f <$> x) = .ok b ↔ ∃ a, x = .ok a ∧ f a = b := by
  cases x <;> simp [Functor.map, Except.map]

theorem analyze_var_ok {σ : AState} {y : Var} {i : VarInfo} (h : σ.lookup y = some i) :
    analyze σ (.var y) = .ok ⟨i.ty, [⟨Root.frame y, []⟩], true, true, y⟩ := by
  simp [analyze, h]
  rfl

theorem copy_var_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (y : Var)
    (t : Typed) (h : checkExpr sigs σ live held (.copy (.var y)) = .ok t) :
    ∃ i, σ.lookup y = some i ∧ i.init = .avail ∧ i.ty.isCopy = true ∧ t.ty = i.ty ∧
      t.state = σ ∧ t.loans = loansFor i.ty (σ.loansOf y) ∧
      loansConflict σ live held Mode.shared [⟨Root.frame y, []⟩] none = false := by
  unfold checkExpr at h
  obtain ⟨info, ha, _, ⟨i, hl, hav⟩, _, hcopy, _, hfree, rfl⟩ := by
    simpa only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok] using h
  have hl' : σ.lookup y = some i := by
    cases hq : σ.lookup y with
    | none => simp [analyze, hq] at ha
    | some j =>
      simp only [analyze, hq, pure_ok] at ha
      subst ha
      simpa [hq] using hl
  rw [analyze_var_ok hl'] at ha
  have := Except.ok.inj ha
  subst this
  exact ⟨i, hl', hav, hcopy, rfl, rfl, by simp, by simpa using hfree⟩

theorem borrow_var_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (m : Mode) (y : Var) (t : Typed)
    (h : checkExpr sigs σ live held (.borrow m (.var y)) = .ok t) :
    ∃ i, σ.lookup y = some i ∧ i.init = .avail ∧ i.ty.hasBorrow = false ∧
      t.ty = (match m with | .shared => Ty.sharedRef i.ty | .exclusive => Ty.mutRef i.ty) ∧
      t.state = σ ∧ t.loans = [{ loc := ⟨Root.frame y, []⟩, mode := m }] ∧
      loansConflict σ live held m [⟨Root.frame y, []⟩] none = false := by
  unfold checkExpr at h
  obtain ⟨info, ha, _, ⟨i, hl, hav⟩, _, hty, _, _, _, hfree, rfl⟩ := by
    simpa only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok,
      except_map_ok] using h
  have hl' : σ.lookup y = some i := by
    cases hq : σ.lookup y with
    | none => simp [analyze, hq] at ha
    | some j =>
      simp only [analyze, hq, pure_ok] at ha
      subst ha
      simpa [hq] using hl
  rw [analyze_var_ok hl'] at ha
  have := Except.ok.inj ha
  subst this
  have hwf : (i.ty.wellFormed && !i.ty.hasBorrow) = true := hty
  have hnb : i.ty.hasBorrow = false := (by simpa using hwf : _ ∧ _).2
  exact ⟨i, hl', hav, hnb, by cases m <;> rfl, rfl, by simp, by simpa using hfree⟩

theorem refTy_of_kind {ty : Ty} {m : Mode} (h : ty = m.refTy) : ty.hasBorrow = true := by
  subst h
  cases m <;> simp [Mode.refTy, Ty.hasBorrow]

theorem scalar_eval (sigs : List Sig) {σ : AState} {live : List Var} {held : List Loan}
    {c : Config} (hres : c.result = none) (later : List Var) :
    ∀ (e : Expr) (t : Typed), e.scalar = true → SInv σ (e.vars ++ live) c →
      (∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live) →
      checkExpr sigs σ live held e = .ok t → ScalarEval sigs σ c later e t
  | .int k, t, _, _, _, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    exact ⟨rfl, ⟨Val.int k, by simp [evalExpr], Or.inl ⟨rfl, k, rfl⟩⟩⟩
  | .copy (.var y), t, _, hI, hks, h => by
    obtain ⟨i, hl, hav, hcp, hty, hst, hloans, hfree⟩ := copy_var_inv sigs σ live held y t h
    obtain ⟨a, hea⟩ := hI.addr hl
    have hy : y ∈ (Expr.copy (.var y)).vars ++ live := by simp [Expr.vars, Place.root]
    have hIl : SInv σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    have hacc := access_var hIl.injective hIl.cover (by simp [hres]) (Cover.nil c held)
      (H := []) (held := held) hea Mode.shared later hks hfree
    obtain ⟨_, hk⟩ := hI.vals y i a hl hea
    refine ⟨hst, ?_⟩
    rcases hk with ⟨hi, k, hk⟩ | ⟨m, r, hi, hk⟩
    · refine ⟨Val.int k, ?_, Or.inl ⟨by rw [hty, hi], k, rfl⟩⟩
      simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole]
    · cases m
      · have hcov := hI.cover y hy a _ hea hk
        refine ⟨Val.sharedRef r, ?_, Or.inr ⟨Mode.shared, r, by rw [hty, hi], rfl, ?_⟩⟩
        · simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole, Mode.handle]
        · rw [hloans, hi]
          simpa [loansFor, Ty.hasBorrow, Val.refs, Mode.handle, Mode.refTy] using hcov
      · rw [hi] at hcp
        simp [Mode.refTy, Ty.isCopy] at hcp
  | .borrow m (.var y), t, _, hI, hks, h => by
    obtain ⟨i, hl, hav, hnb, hty, hst, hloans, hfree⟩ := borrow_var_inv sigs σ live held m y t h
    obtain ⟨a, hea⟩ := hI.addr hl
    have hIl : SInv σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    have hacc := access_var hIl.injective hIl.cover (by simp [hres]) (Cover.nil c held)
      (H := []) (held := held) hea m later hks hfree
    obtain ⟨_, hk⟩ := hI.vals y i a hl hea
    refine ⟨hst, ?_⟩
    rcases hk with ⟨hi, k, hk⟩ | ⟨m', r, hi, hk⟩
    · refine ⟨m.handle ⟨a, []⟩, ?_, Or.inr ⟨m, ⟨a, []⟩, ?_, rfl, ?_⟩⟩
      · cases m <;> simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole, Mode.handle]
      · rw [hty, hi]; cases m <;> rfl
      · intro hh hhm
        simp only [List.mem_singleton] at hhm
        subst hhm
        exact ⟨rfl, { loc := ⟨Root.frame y, []⟩, mode := m }, by rw [hloans]; simp, rfl, y, i, rfl,
          hea, hl, hi⟩
    · rw [hi] at hnb
      cases m' <;> simp [Mode.refTy, Ty.hasBorrow] at hnb
  | .copy (.deref (.var r)), t, _, hI, hks, h => by
    obtain ⟨info, ha, _, hty, hst⟩ := copy_inv sigs σ live held (.deref (.var r)) t h
    obtain ⟨info', ha', hav, hfree⟩ := copy_free_inv sigs σ live held (.deref (.var r)) t h
    rw [ha] at ha'
    cases ha'
    have hrL : r ∈ (Expr.copy (.deref (.var r))).vars ++ live := by
      simp [Expr.vars, Place.root]
    obtain ⟨hroot, hdir, hity, i, m, tr, ar, z, j, k, hi, hmty, hea, hmem, hcov, hp, hz, hj, hjt,
      hk, hlocs, _⟩ := deref_setup hI hrL ha
    have hIl : SInv σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    rw [hdir, hroot, hlocs] at hfree
    have hacc := access_deref hIl.injective hIl.cover (by simp [hres]) hi hmty hea hmem hcov
      Mode.shared later held hks (by simpa using hfree)
    refine ⟨hst.2, Val.int k, ?_, Or.inl ⟨by rw [hst.1, hity], k, rfl⟩⟩
    simp [evalExpr, hacc, Mem.read, hk, hp, Val.getAt, ensure, Val.whole]
  | .borrow m (.deref (.var r)), t, _, hI, hks, h => by
    obtain ⟨info, ha, hav, hfree, hst, hsh, hex, hloans⟩ :=
      borrow_inv sigs σ live held m (.deref (.var r)) t h
    have hrL : r ∈ (Expr.borrow m (.deref (.var r))).vars ++ live := by
      simp [Expr.vars, Place.root]
    obtain ⟨hroot, hdir, hity, i, m0, tr, ar, z, j, k, hi, hmty, hea, hmem, hcov, hp, hz, hj, hjt,
      hk, hlocs, l0, hl0, hl0m, hl0z⟩ := deref_setup hI hrL ha
    have hIl : SInv σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    rw [hdir, hroot, hlocs] at hfree
    have hacc := access_deref hIl.injective hIl.cover (by simp [hres]) hi hmty hea hmem hcov
      m later held hks (by simpa using hfree)
    have htr : tr = ⟨tr.addr, []⟩ := by
      cases tr
      simp only at hp
      subst hp
      rfl
    refine ⟨hst, m.handle tr, ?_, Or.inr ⟨m, tr, ?_, rfl, ?_⟩⟩
    · cases m <;> simp [evalExpr, hacc, Mem.read, hk, hp, Val.getAt, ensure, Val.whole,
        Mode.handle]
    · cases m
      · rw [hsh rfl, hity]; rfl
      · rw [hex rfl, hity]; rfl
    · intro hh hhm
      simp only [List.mem_singleton] at hhm
      subst hhm
      refine ⟨hp, { loc := ⟨Root.frame z, []⟩, mode := m }, ?_, rfl, z, j, rfl, hz, hj, hjt⟩
      rw [hloans, hlocs]
      exact List.mem_map.mpr ⟨l0.loc, List.mem_map.mpr ⟨l0, List.mem_filter.mpr ⟨hl0, hl0m⟩, rfl⟩,
        by rw [hl0z]⟩
  | .unit, _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .openResource, _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .copy (.fst _), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .copy (.snd _), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.fst _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.snd _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .copy (.deref (.deref _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .move _, _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.fst _), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.snd _), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.fst _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.snd _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .borrow _ (.deref (.deref _)), _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .alloc _, _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .pair _ _, _, hs, _, _, _ => by simp [Expr.scalar] at hs
  | .call _ _, _, hs, _, _, _ => by simp [Expr.scalar] at hs

end MosaicCore
