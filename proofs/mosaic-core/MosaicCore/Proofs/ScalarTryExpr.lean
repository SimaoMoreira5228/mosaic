import MosaicCore.Proofs.ScalarTryInv
import MosaicCore.Proofs.ScalarExpr

namespace MosaicCore

def SValE (c : Config) (σ : AState) (ty : Ty) (loans : List Loan) (v : Val) : Prop :=
  (ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
    (∃ (m : Mode) (r : Ref), ty = m.refTy ∧ v = m.handle r ∧ CoverT c σ [(m, r)] loans) ∨
      (ty = Ty.enum Ty.int Ty.int ∧ ∃ (tag : Bool) (p : Int), v = Val.variant tag (Val.int p))

structure ScalarEvalE (sigs : List Sig) (σ : AState) (c : Config) (later : List Var) (e : Expr)
    (t : Typed) : Prop where
  state : t.state = σ
  value : ∃ v, evalExpr sigs c later [] e = some ⟨v, c.mem, c.next, []⟩ ∧
    SValE c σ t.ty t.loans v
  shape : t.ty = Ty.enum Ty.int Ty.int → e.variantLike = true

theorem Expr.scalarTry_of_scalarInt (E : List Var) :
    ∀ e : Expr, e.scalarInt E = true → e.scalarTry E = true
  | .int n, _ => rfl
  | .copy (.var y), h => h
  | .copy (.deref (.var y)), h => h
  | .unit, h => by simp [Expr.scalarInt] at h
  | .openResource, h => by simp [Expr.scalarInt] at h
  | .copy (.fst _), h => by simp [Expr.scalarInt] at h
  | .copy (.snd _), h => by simp [Expr.scalarInt] at h
  | .copy (.deref (.fst _)), h => by simp [Expr.scalarInt] at h
  | .copy (.deref (.snd _)), h => by simp [Expr.scalarInt] at h
  | .copy (.deref (.deref _)), h => by simp [Expr.scalarInt] at h
  | .move _, h => by simp [Expr.scalarInt] at h
  | .borrow _ _, h => by simp [Expr.scalarInt] at h
  | .alloc _, h => by simp [Expr.scalarInt] at h
  | .pair _ _, h => by simp [Expr.scalarInt] at h
  | .variant _ _ _ _, h => by simp [Expr.scalarInt] at h
  | .call _ _, h => by simp [Expr.scalarInt] at h

theorem scalar_state_e (sigs : List Sig) (σ : AState) (E : List Var) (live : List Var)
    (held : List Loan) :
    ∀ (e : Expr) (t : Typed), e.scalarTry E = true → checkExpr sigs σ live held e = .ok t →
      t.state = σ
  | .int k, t, _, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    rfl
  | .copy (.var y), t, _, h => by
    obtain ⟨i, hl, hav, hcp, hty, hst, hloans, hfree⟩ :=
      copy_var_inv sigs σ live held y t h
    exact hst
  | .borrow m (.var y), t, _, h => by
    obtain ⟨i, hl, hav, hnb, hty, hst, hloans, hfree⟩ :=
      borrow_var_inv sigs σ live held m y t h
    exact hst
  | .copy (.deref (.var y)), t, _, h => by
    obtain ⟨info, ha, hav, hcp, hty, hst⟩ := copy_inv sigs σ live held (.deref (.var y)) t h
    exact hst
  | .borrow m (.deref (.var y)), t, _, h => by
    obtain ⟨info, ha, hav, hfree, hst, hsh, hex, hloans⟩ :=
      borrow_inv sigs σ live held m (.deref (.var y)) t h
    exact hst
  | .variant left right tag payload, t, hs, h => by
    simp only [Expr.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨⟨hl, hr⟩, hspInt⟩ := hs
    have hleft : left = Ty.int := by simpa using hl
    have hright : right = Ty.int := by simpa using hr
    subst hleft
    subst hright
    obtain ⟨tp, htp, _, _, hty, _, htr, hst, _⟩ :=
      variant_inv sigs σ live held Ty.int Ty.int tag payload t h
    have hsp : payload.scalarTry E = true := Expr.scalarTry_of_scalarInt E payload hspInt
    have hstp := scalar_state_e sigs σ E live held payload tp hsp htp
    rw [hst, hstp]
  | .unit, _, hs, _ => by simp [Expr.scalarTry] at hs
  | .openResource, _, hs, _ => by simp [Expr.scalarTry] at hs
  | .copy (.fst _), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .copy (.snd _), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.fst _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.snd _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.deref _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .move _, _, hs, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.fst _), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.snd _), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.fst _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.snd _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.deref _)), _, hs, _ => by simp [Expr.scalarTry] at hs
  | .alloc _, _, hs, _ => by simp [Expr.scalarTry] at hs
  | .pair _ _, _, hs, _ => by simp [Expr.scalarTry] at hs
  | .call _ _, _, hs, _ => by simp [Expr.scalarTry] at hs

theorem deref_setup_e {σ : AState} {L : List Var} {c : Config} (hI : SInvE σ L c) {r : Var}
    (hr : r ∈ L) {info : PInfo} (ha : analyze σ (.deref (.var r)) = .ok info) :
    DerefSetup σ c r info := by
  obtain ⟨i, hi⟩ := analyze_deref_lookup ha
  obtain ⟨ar, hea⟩ := hI.addr hi
  rcases hI.vals r i ar hi hea with ⟨_, hcase⟩ | ⟨hmv, hty, hgone⟩
  · rcases hcase with ⟨hty, _, _⟩ | ⟨hty, _, _, _⟩ | ⟨m, t, hty, hmem⟩
    · exfalso
      have hv : analyze σ (.var r) = .ok ⟨i.ty, [⟨Root.frame r, []⟩], true, true, r⟩ := by
        simp [analyze, hi]
        rfl
      unfold analyze at ha
      rw [hv] at ha
      simp [bind, Except.bind, hty, throw, throwThe, MonadExceptOf.throw] at ha
    · exfalso
      have hv : analyze σ (.var r) = .ok ⟨i.ty, [⟨Root.frame r, []⟩], true, true, r⟩ := by
        simp [analyze, hi]
        rfl
      unfold analyze at ha
      rw [hv] at ha
      simp [bind, Except.bind, hty, throw, throwThe, MonadExceptOf.throw] at ha
    · obtain ⟨hty', hroot, hdir, hlocs, _⟩ := analyze_deref_var hi hty ha
      have hcov := hI.cover r hr ar _ hea hmem
      have hcov' : CoverT c σ [(m, t)] (σ.loansOf r) := by
        cases m <;> simpa [Mode.handle, Val.refs] using hcov
      obtain ⟨hp, l, hl, hlm, z, j, hlz, hlk, hj, hjt⟩ := hcov' (m, t) (by simp)
      obtain ⟨_, k, hk⟩ := hI.int_cell hj hlk hjt
      exact ⟨hroot, hdir, hty', i, m, t, ar, z, j, k, hi, hty, hea, hmem, hcov', hp, hlk, hj, hjt,
        hk, hlocs, l, hl, by simpa using hlm, hlz⟩
  · exfalso
    have hv : analyze σ (.var r) = .ok ⟨i.ty, [⟨Root.frame r, []⟩], true, true, r⟩ := by
      simp [analyze, hi]
      rfl
    unfold analyze at ha
    rw [hv] at ha
    simp [bind, Except.bind, hty, throw, throwThe, MonadExceptOf.throw] at ha

theorem scalar_eval_e (sigs : List Sig) {σ : AState} {E : List Var} {live : List Var}
    {held : List Loan} {c : Config}
    (hres : (c.result.map Val.refs).getD [] = [])
    (hE : ∀ y i, σ.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E) (later : List Var) :
    ∀ (e : Expr) (t : Typed), e.scalarTry E = true → SInvE σ (e.vars ++ live) c →
      (∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live) →
      checkExpr sigs σ live held e = .ok t → ScalarEvalE sigs σ c later e t
  | .int k, t, _, _, _, h => by
    simp only [checkExpr, pure_ok] at h
    subst h
    refine ⟨rfl, ?_, ?_⟩
    · exact ⟨Val.int k, by simp [evalExpr], Or.inl ⟨rfl, k, rfl⟩⟩
    · intro hty; cases hty
  | .copy (.var y), t, hs, hI, hks, h => by
    have hyE : y ∉ E := of_decide_eq_true (by simpa [Expr.scalarTry] using hs)
    obtain ⟨i, hl, hav, hcp, hty, hst, hloans, hfree⟩ :=
      copy_var_inv sigs σ live held y t h
    obtain ⟨a, hea⟩ := hI.addr hl
    have hy : y ∈ (Expr.copy (.var y)).vars ++ live := by simp [Expr.vars, Place.root]
    have hIl : SInvE σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    have hacc := access_var hIl.injective hIl.cover hres (Cover.nil c held)
      (H := []) (held := held) hea Mode.shared later hks hfree
    have hshape : t.ty = Ty.enum Ty.int Ty.int → (Expr.copy (.var y)).variantLike = true := by
      intro htye
      have hiEnum : i.ty = Ty.enum Ty.int Ty.int := by rw [← hty]; exact htye
      exact absurd (hE y i hl hiEnum) hyE
    rcases hI.vals y i a hl hea with ⟨_, hcase⟩ | ⟨hmv, _, _⟩
    · refine ⟨hst, ?_, hshape⟩
      rcases hcase with ⟨hi, k, hk⟩ | ⟨het, tag, p, hk⟩ | ⟨m, r, hi, hk⟩
      · refine ⟨Val.int k, ?_, Or.inl ⟨by rw [hty, hi], k, rfl⟩⟩
        simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole]
      · exact absurd (hE y i hl het) hyE
      · cases m
        · have hcov := hI.cover y hy a _ hea hk
          refine ⟨Val.sharedRef r, ?_, Or.inr (Or.inl ⟨Mode.shared, r, ?_, rfl, ?_⟩)⟩
          · simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole, Mode.handle]
          · rw [hty, hi]
          · rw [hloans, hi]
            simpa [loansFor, Ty.hasBorrow, Val.refs, Mode.handle, Mode.refTy] using hcov
        · rw [hi] at hcp
          simp [Mode.refTy, Ty.isCopy] at hcp
    · rw [hav] at hmv; cases hmv
  | .borrow m (.var y), t, hs, hI, hks, h => by
    have hyE : y ∉ E := of_decide_eq_true (by simpa [Expr.scalarTry] using hs)
    obtain ⟨i, hl, hav, hnb, hty, hst, hloans, hfree⟩ :=
      borrow_var_inv sigs σ live held m y t h
    obtain ⟨a, hea⟩ := hI.addr hl
    have hy : y ∈ (Expr.borrow m (.var y)).vars ++ live := by simp [Expr.vars, Place.root]
    have hIl : SInvE σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    have hacc := access_var hIl.injective hIl.cover hres (Cover.nil c held)
      (H := []) (held := held) hea m later hks hfree
    have hshape : t.ty = Ty.enum Ty.int Ty.int → (Expr.borrow m (.var y)).variantLike = true := by
      intro htye
      cases m
      · rw [hty] at htye; cases htye
      · rw [hty] at htye; cases htye
    rcases hI.vals y i a hl hea with ⟨_, hcase⟩ | ⟨hmv, _, _⟩
    · refine ⟨hst, ?_, hshape⟩
      rcases hcase with ⟨hi, k, hk⟩ | ⟨het, tag, p, hk⟩ | ⟨m', r, hi, hk⟩
      · refine ⟨m.handle ⟨a, []⟩, ?_, Or.inr (Or.inl ⟨m, ⟨a, []⟩, ?_, rfl, ?_⟩)⟩
        · cases m <;> simp [evalExpr, hacc, Mem.read, hk, Val.getAt, ensure, Val.whole,
            Mode.handle]
        · rw [hty, hi]; cases m <;> rfl
        · intro hh hhm
          simp only [List.mem_singleton] at hhm
          subst hhm
          exact ⟨rfl, { loc := ⟨Root.frame y, []⟩, mode := m }, by rw [hloans]; simp, rfl, y, i,
            rfl, hea, hl, hi⟩
      · exact absurd (hE y i hl het) hyE
      · rw [hi] at hnb
        cases m' <;> simp [Mode.refTy, Ty.hasBorrow] at hnb
    · rw [hav] at hmv; cases hmv
  | .copy (.deref (.var r)), t, hs, hI, hks, h => by
    obtain ⟨info, ha, hav, hcp, hty, hst⟩ :=
      copy_inv sigs σ live held (.deref (.var r)) t h
    obtain ⟨info', ha', hav', hfree⟩ :=
      copy_free_inv sigs σ live held (.deref (.var r)) t h
    rw [ha] at ha'
    cases ha'
    have hrL : r ∈ (Expr.copy (.deref (.var r))).vars ++ live := by
      simp [Expr.vars, Place.root]
    obtain ⟨hroot, hdir, hity, i, m, tr, ar, z, j, k, hi, hmty, hea, hmem, hcov, hp, hz, hj, hjt,
      hk, hlocs, _⟩ := deref_setup_e hI hrL ha
    have hIl : SInvE σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    rw [hdir, hroot, hlocs] at hfree
    have hacc := access_deref hIl.injective hIl.cover hres hi hmty hea hmem hcov
      Mode.shared later held hks (by simpa using hfree)
    have ht : t.ty = Ty.int := hty.trans hity
    refine ⟨hst, ?_, ?_⟩
    · exact ⟨Val.int k, by
        simp [evalExpr, hacc, Mem.read, hk, hp, Val.getAt, ensure, Val.whole],
        Or.inl ⟨ht, k, rfl⟩⟩
    · intro htye; rw [ht] at htye; cases htye
  | .borrow m (.deref (.var r)), t, hs, hI, hks, h => by
    obtain ⟨info, ha, hav, hfree, hst, hsh, hex, hloans⟩ :=
      borrow_inv sigs σ live held m (.deref (.var r)) t h
    have hrL : r ∈ (Expr.borrow m (.deref (.var r))).vars ++ live := by
      simp [Expr.vars, Place.root]
    obtain ⟨hroot, hdir, hity, i, m0, tr, ar, z, j, k, hi, hmty, hea, hmem, hcov, hp, hz, hj, hjt,
      hk, hlocs, l0, hl0, hl0m, hl0z⟩ := deref_setup_e hI hrL ha
    have hIl : SInvE σ live c := hI.mono fun z hz => List.mem_append.mpr (Or.inr hz)
    rw [hdir, hroot, hlocs] at hfree
    have hacc := access_deref hIl.injective hIl.cover hres hi hmty hea hmem hcov
      m later held hks (by simpa using hfree)
    have htr : tr = ⟨tr.addr, []⟩ := by
      cases tr
      simp only at hp
      subst hp
      rfl
    have hshape : t.ty = Ty.enum Ty.int Ty.int →
        (Expr.borrow m (.deref (.var r))).variantLike = true := by
      intro htye
      cases m
      · rw [hsh rfl] at htye; cases htye
      · rw [hex rfl] at htye; cases htye
    refine ⟨hst, ?_, hshape⟩
    refine ⟨m.handle tr, ?_, Or.inr (Or.inl ⟨m, tr, ?_, rfl, ?_⟩)⟩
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
  | .variant left right tag payload, t, hs, hI, hks, h => by
    simp only [Expr.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨⟨hl, hr⟩, hspInt⟩ := hs
    have hleft : left = Ty.int := by simpa using hl
    have hright : right = Ty.int := by simpa using hr
    subst hleft
    subst hright
    obtain ⟨tp, htp, _, _, hty, hl0, htr, hst, hloans⟩ :=
      variant_inv sigs σ live held Ty.int Ty.int tag payload t h
    have hsp : payload.scalarTry E = true := Expr.scalarTry_of_scalarInt E payload hspInt
    obtain ⟨hstp, hvalp⟩ := scalar_eval_e sigs (E := E) hres hE later payload tp hsp
      (by simpa [Expr.vars] using hI) hks htp
    obtain ⟨v, hev, hsv⟩ := hvalp
    have hpty : tp.ty = Ty.int := by simpa using hty
    refine ⟨by rw [hst, hstp], ?_, by intro _; rfl⟩
    rcases hsv with ⟨_, j, rfl⟩ | ⟨m, r, htyr, _, _⟩ | ⟨hty2, _, _⟩
    · refine ⟨Val.variant tag (Val.int j), ?_, Or.inr (Or.inr ⟨htr, tag, j, rfl⟩)⟩
      simp [evalExpr, hev]
    · rw [hpty] at htyr
      exact False.elim (by cases m <;> simp [Mode.refTy] at htyr)
    · rw [hpty] at hty2
      exact False.elim (by cases hty2)
  | .unit, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .openResource, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .copy (.fst _), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .copy (.snd _), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.fst _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.snd _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .copy (.deref (.deref _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .move _, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.fst _), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.snd _), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.fst _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.snd _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .borrow _ (.deref (.deref _)), _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .alloc _, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .pair _ _, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs
  | .call _ _, _, hs, _, _, _ => by simp [Expr.scalarTry] at hs

end MosaicCore
