import MosaicCore.Proofs.ScalarInv

namespace MosaicCore

theorem analyze_deref_var {σ : AState} {r : Var} {i : VarInfo} {m : Mode} {info : PInfo}
    (hl : σ.lookup r = some i) (hty : i.ty = m.refTy)
    (h : analyze σ (.deref (.var r)) = .ok info) :
    info.ty = Ty.int ∧ info.root = r ∧ info.direct = false ∧
      info.locs = ((σ.loansOf r).filter fun l => l.mode == m).map (·.loc) ∧
      info.writable = (m == Mode.exclusive) := by
  have hv : analyze σ (.var r) = .ok ⟨i.ty, [⟨Root.frame r, []⟩], true, true, r⟩ := by
    simp [analyze, hl]
    rfl
  unfold analyze at h
  rw [hv] at h
  cases m <;> simp only [Mode.refTy] at hty <;>
    simp only [bind, Except.bind, hty, require_ok, pure, Except.pure] at h <;>
    (simp only [require] at h; split at h <;> first
      | (simp [throw, throwThe, MonadExceptOf.throw, pure, Except.pure] at h; done)
      | (have h' := Except.ok.inj h; subst h'; simp))

theorem live_member {c : Config} {ex : Option Var} {later : List Var} {m : Mode} {r : Ref}
    (hres : (c.result.map Val.refs).getD [] = []) (hmem : (m, r) ∈ c.liveRefs ex later) :
    ∃ y a v, y ∈ c.ks.flatMap Task.vars ++ later ∧ (some y == ex) = false ∧
      c.env.lookup y = some a ∧ c.mem a = some v ∧ (m, r) ∈ v.refs := by
  simp only [Config.liveRefs, hres, List.append_nil, List.mem_flatMap, List.mem_filter] at hmem
  obtain ⟨y, ⟨hy, hyex⟩, hyref⟩ := hmem
  cases hl : c.env.lookup y with
  | none => simp [hl] at hyref
  | some a =>
    cases hv : c.mem a with
    | none => simp [hl, hv] at hyref
    | some v =>
      simp only [hl, hv] at hyref
      exact ⟨y, a, v, hy, by simpa using hyex, hl, hv, hyref⟩

theorem live_no_conflict_at {c : Config} {σ : AState} {live : List Var} (hinj : EnvInjective c)
    (hEC : EnvCoverT c σ live) (hres : (c.result.map Val.refs).getD [] = []) {t : Ref}
    {locs : List Loc} {z : Var} (hz : c.env.lookup z = some t.addr)
    (hloc : (⟨Root.frame z, t.path.map Step.toP⟩ : Loc) ∈ locs) (access : Mode)
    (ex : Option Var) (later : List Var) (held : List Loan)
    (hlive : ∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live)
    (hfree : loansConflict σ live held access locs ex = false) :
    conflicts (c.liveRefs ex later) access t = false := by
  cases hcon : conflicts (c.liveRefs ex later) access t
  · rfl
  exfalso
  simp only [conflicts, List.any_eq_true, Bool.and_eq_true, Bool.or_eq_true] at hcon
  obtain ⟨⟨m, r⟩, hmem, hover, hmode⟩ := hcon
  obtain ⟨y, a0, v, hy, hyex, hl, hv, hyref⟩ := live_member hres hmem
  obtain ⟨hp, l, hl', hlm, z', j, hlz, hlk, _⟩ := hEC y (hlive y hy) a0 v hl hv (m, r) hyref
  simp only [Ref.overlaps, Bool.and_eq_true, beq_iff_eq, Bool.or_eq_true] at hover
  obtain ⟨haddr, hpre⟩ := hover
  have hzz : z' = z := hinj z' z _ hlk (by rw [haddr]; exact hz)
  subst hzz
  have hstatic : loansConflict σ live held access locs ex = true := by
    simp only [loansConflict, List.any_eq_true, List.mem_append, List.mem_flatMap]
    refine ⟨l, Or.inl ⟨y, hlive y hy, ?_⟩, ?_⟩
    · simp [hyex, hl']
    simp only [Bool.and_eq_true, List.any_eq_true]
    refine ⟨⟨_, hloc, ?_⟩, ?_⟩
    · simp [Loc.overlaps, hlz]
    · simp only [Bool.or_eq_true, beq_iff_eq] at hmode ⊢
      rcases hmode with h | h
      · exact Or.inl h
      · exact Or.inr (by rw [hlm]; exact h)
  rw [hfree] at hstatic
  simp at hstatic

theorem live_no_conflict_refcell {c : Config} {σ : AState} {live : List Var}
    (hinj : EnvInjective c) (hEC : EnvCoverT c σ live)
    (hres : (c.result.map Val.refs).getD [] = []) {r : Var} {a : Addr} {i : VarInfo}
    (hea : c.env.lookup r = some a) (hi : σ.lookup r = some i) (hty : i.ty ≠ Ty.int)
    (access : Mode) (ex : Option Var) (later : List Var)
    (hlive : ∀ y ∈ c.ks.flatMap Task.vars ++ later, y ∈ live) :
    conflicts (c.liveRefs ex later) access ⟨a, []⟩ = false := by
  cases hcon : conflicts (c.liveRefs ex later) access ⟨a, []⟩
  · rfl
  exfalso
  simp only [conflicts, List.any_eq_true, Bool.and_eq_true, Bool.or_eq_true] at hcon
  obtain ⟨⟨m, rf⟩, hmem, hover, _⟩ := hcon
  obtain ⟨y, a0, v, hy, _, hl, hv, hyref⟩ := live_member hres hmem
  obtain ⟨_, l, _, _, z', j, _, hlk, hj, hjt⟩ := hEC y (hlive y hy) a0 v hl hv (m, rf) hyref
  simp only [Ref.overlaps, Bool.and_eq_true, beq_iff_eq] at hover
  have hzz : z' = r := hinj z' r _ hlk (by rw [hover.1]; exact hea)
  subst hzz
  rw [hi] at hj
  cases hj
  exact hty hjt

theorem access_var {c : Config} {σ : AState} {live : List Var} (hinj : EnvInjective c)
    (hEC : EnvCoverT c σ live) (hres : (c.result.map Val.refs).getD [] = [])
    {H : List (Mode × Ref)} {held : List Loan} (hc : Cover c H held) {y : Var} {a : Addr}
    (hea : c.env.lookup y = some a) (access : Mode) (later : List Var)
    (hlive : ∀ z ∈ c.ks.flatMap Task.vars ++ later, z ∈ live)
    (hfree : loansConflict σ live held access [⟨Root.frame y, []⟩] none = false) :
    accessRef c later H access (.var y) = some ⟨a, []⟩ := by
  have := accessRef_flat_live hinj hEC.toCover hres hc (p := Place.var y) rfl hea access later
    hlive (by simpa [Place.flatPath, Place.root] using hfree)
  simpa [Place.flatPath] using this

theorem access_deref {c : Config} {σ : AState} {live : List Var} (hinj : EnvInjective c)
    (hEC : EnvCoverT c σ live) (hres : (c.result.map Val.refs).getD [] = [])
    {r : Var} {ar : Addr} {i : VarInfo} {m : Mode} {t : Ref} (hl : σ.lookup r = some i)
    (hty : i.ty = m.refTy) (hea : c.env.lookup r = some ar)
    (hmem : c.mem ar = some (m.handle t)) (hcov : CoverT c σ [(m, t)] (σ.loansOf r))
    (access : Mode) (later : List Var) (held : List Loan)
    (hlive : ∀ z ∈ c.ks.flatMap Task.vars ++ later, z ∈ live)
    (hfree : loansConflict σ live held access
      (((σ.loansOf r).filter fun l => l.mode == m).map (·.loc)) (some r) = false) :
    accessRef c later [] access (.deref (.var r)) = some t := by
  have hne : i.ty ≠ Ty.int := by
    rw [hty]; cases m <;> simp [Mode.refTy]
  have h1 := live_no_conflict_refcell hinj hEC hres hea hl hne Mode.shared (some r) later hlive
  obtain ⟨hp, l, hl', hlm, z, j, hlz, hlk, hj, hjt⟩ := hcov (m, t) (by simp)
  have h2 := live_no_conflict_at hinj hEC hres (t := t) (z := z) hlk
    (locs := ((σ.loansOf r).filter fun l => l.mode == m).map (·.loc))
    (by
      refine List.mem_map.mpr ⟨l, List.mem_filter.mpr ⟨hl', by simpa using hlm⟩, ?_⟩
      rw [hlz, hp]; rfl) access (some r) later held hlive hfree
  cases m <;> simp [accessRef, resolve, Place.root, hea, h1, h2, Mem.read, hmem, Val.getAt, Mode.handle,
    ensure]

theorem Mode.refTy_ne_int (m : Mode) : m.refTy ≠ Ty.int := by
  cases m <;> simp [Mode.refTy]

theorem analyze_deref_lookup {σ : AState} {r : Var} {info : PInfo}
    (h : analyze σ (.deref (.var r)) = .ok info) : ∃ i, σ.lookup r = some i := by
  cases hq : σ.lookup r with
  | none => simp [analyze, hq, bind, Except.bind] at h
  | some i => exact ⟨i, rfl⟩

structure DerefSetup (σ : AState) (c : Config) (r : Var) (info : PInfo) : Prop where
  root : info.root = r
  direct : info.direct = false
  ty : info.ty = Ty.int
  locs_eq : ∃ (i : VarInfo) (m : Mode) (t : Ref) (ar : Addr) (z : Var) (j : VarInfo) (k : Int),
    σ.lookup r = some i ∧ i.ty = m.refTy ∧ c.env.lookup r = some ar ∧
      c.mem ar = some (m.handle t) ∧ CoverT c σ [(m, t)] (σ.loansOf r) ∧ t.path = [] ∧
      c.env.lookup z = some t.addr ∧ σ.lookup z = some j ∧ j.ty = Ty.int ∧
      c.mem t.addr = some (Val.int k) ∧
      info.locs = ((σ.loansOf r).filter fun l => l.mode == m).map (·.loc) ∧
      (∃ l ∈ σ.loansOf r, l.mode == m ∧ l.loc = ⟨Root.frame z, []⟩)

theorem deref_setup {σ : AState} {L : List Var} {c : Config} (hI : SInv σ L c) {r : Var}
    (hr : r ∈ L) {info : PInfo} (ha : analyze σ (.deref (.var r)) = .ok info) :
    DerefSetup σ c r info := by
  obtain ⟨i, hi⟩ := analyze_deref_lookup ha
  obtain ⟨ar, hea⟩ := hI.addr hi
  obtain ⟨_, hk⟩ := hI.vals r i ar hi hea
  rcases hk with ⟨hty, k, _⟩ | ⟨m, t, hty, hmem⟩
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
    obtain ⟨_, hkz⟩ := hI.vals z j t.addr hj hlk
    rcases hkz with ⟨_, k, hk⟩ | ⟨m', t', hty2, _⟩
    · exact ⟨hroot, hdir, hty', i, m, t, ar, z, j, k, hi, hty, hea, hmem, hcov', hp, hlk, hj, hjt,
        hk, hlocs, l, hl, by simpa using hlm, hlz⟩
    · exact absurd (hty2.symm.trans hjt) (Mode.refTy_ne_int m')

end MosaicCore
