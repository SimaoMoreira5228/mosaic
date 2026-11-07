import MosaicCore.Proofs.ScalarTryExpr
import MosaicCore.Proofs.ScalarLocals

namespace MosaicCore

theorem exit_guard_e {σ0 : AState} {i : VarInfo} {x : Var} {L : List Var}
    (hnd : (((x, i) :: σ0).map Prod.fst).Nodup)
    (hfree : loansConflict ((x, i) :: σ0) L [] Mode.exclusive [⟨Root.frame x, []⟩] none = false) :
    ∀ y ∈ L, ∀ l ∈ σ0.loansOf y, l.loc.root ≠ Root.frame x := by
  intro y hy l hl hroot
  have hyx : y ≠ x := by
    intro e
    subst e
    simp only [List.map_cons, List.nodup_cons] at hnd
    have : σ0.lookup y = none := lookup_none_of_not_key _ _ hnd.1
    simp [AState.loansOf, this] at hl
  have hl' : l ∈ AState.loansOf ((x, i) :: σ0) y := by
    simpa [AState.loansOf, lookup_cons_ne x y _ _ hyx] using hl
  have : loansConflict ((x, i) :: σ0) L [] Mode.exclusive [⟨Root.frame x, []⟩] none = true := by
    simp only [loansConflict, List.any_eq_true, List.mem_append, List.mem_flatMap]
    refine ⟨l, Or.inl ⟨y, hy, ?_⟩, ?_⟩
    · simpa using hl'
    · simp [Loc.overlaps, hroot]
  rw [hfree] at this
  simp at this

theorem exit_scope_e (sigs : List Sig) {σ0 : AState} {i : VarInfo} {x : Var} {a : Addr}
    {env0 : List (Var × Addr)} {L : List Var} (c : Config) (rest : List Task)
    (h : SInvE ((x, i) :: σ0) L c) (henv : c.env = (x, a) :: env0)
    (hres : (c.result.map Val.refs).getD [] = [])
    (hrest : ∀ y ∈ rest.flatMap Task.vars, y ∈ L)
    (hfree : loansConflict ((x, i) :: σ0) L [] Mode.exclusive [⟨Root.frame x, []⟩] none = false) :
    ∃ c', Reaches sigs (c.withKs (Task.exitScope a :: rest)) (c'.withKs rest) ∧
      SInvE σ0 L c' ∧ c'.env = env0 ∧ c'.result = c.result ∧ c'.defers = c.defers := by
  have hea : c.env.lookup x = some a := by simp [henv]
  have hia : ((x, i) :: σ0).lookup x = some i := by simp [List.lookup]
  have hcell : (c.mem a).isSome = true := (h.cells a).mpr (by simp [henv])
  obtain ⟨v, hv⟩ := Option.isSome_iff_exists.mp hcell
  have hno : conflicts ((c.withKs (Task.popEnv :: rest)).liveRefs none []) Mode.exclusive
      ⟨a, []⟩ = false := by
    have := liveRefs_no_conflict (c := c.withKs (Task.popEnv :: rest)) (σ := (x, i) :: σ0)
      (live := L) h.injective h.cover.toCover hres (Cover.nil _ []) (p := Place.var x) hea
      Mode.exclusive none [] (fun y hy => hrest y (by simpa [Task.vars] using hy)) hfree
    simpa [Place.flatPath] using this
  let cMid : Config := c.withKs (Task.freeCell a :: Task.popEnv :: rest)
  have s1 := step_exitScope (sigs := sigs) c rest a v hv
  have s3 : step sigs cMid =
      some ((cMid.withKs (Task.popEnv :: rest)).withMem (c.mem.set a none)) := by
    rw [step_freeCell]
    have hno' := hno
    simp only [Config.withKs] at hno'
    simp [releaseCell, hv, hno', ensure, Config.withKs, Config.withMem, cMid]
  have s4 := step_popEnv (sigs := sigs) ((cMid.withKs (Task.popEnv :: rest)).withMem
    (c.mem.set a none)) rest
  let c' : Config := ((c.withMem (c.mem.set a none)).withEnv env0).withKs rest
  have hs4 : step sigs ((cMid.withKs (Task.popEnv :: rest)).withMem (c.mem.set a none)) =
      some (c'.withKs rest) := by
    simpa [Config.withKs, Config.withMem, Config.withEnv, henv, c', cMid] using s4
  have hstepReach : Reaches sigs (c.withKs (Task.exitScope a :: rest)) (c'.withKs rest) := by
    rcases h.vals x i a hia hea with ⟨_, hc⟩ | ⟨_, _, hv'⟩
    · rcases hc with ⟨_, k, hk⟩ | ⟨_, tag, p, hk⟩ | ⟨m, r, _, hk⟩
      · rw [hv] at hk; cases hk
        have hdrop := step_dropVal_plain (sigs := sigs) c (Task.freeCell a :: Task.popEnv :: rest)
          (Val.int k) (by simp) (by simp) (by simp) (by simp)
        exact Reaches.step s1 (Reaches.step hdrop (Reaches.step s3 (Reaches.step hs4 (Reaches.refl _))))
      · rw [hv] at hk; cases hk
        have st := step_dropVal_variant (sigs := sigs) c (Task.freeCell a :: Task.popEnv :: rest)
          tag (Val.int p)
        have sp := step_dropVal_plain (sigs := sigs) c (Task.freeCell a :: Task.popEnv :: rest)
          (Val.int p) (by simp) (by simp) (by simp) (by simp)
        exact Reaches.step s1 (Reaches.step st (Reaches.step sp
          (Reaches.step s3 (Reaches.step hs4 (Reaches.refl _)))))
      · rw [hv] at hk; cases hk
        cases m
        · have hdrop := step_dropVal_plain (sigs := sigs) c
              (Task.freeCell a :: Task.popEnv :: rest) (Val.sharedRef r)
              (by simp) (by simp) (by simp) (by simp)
          exact Reaches.step s1 (Reaches.step hdrop
            (Reaches.step s3 (Reaches.step hs4 (Reaches.refl _))))
        · have hdrop := step_dropVal_plain (sigs := sigs) c
              (Task.freeCell a :: Task.popEnv :: rest) (Val.mutRef r)
              (by simp) (by simp) (by simp) (by simp)
          exact Reaches.step s1 (Reaches.step hdrop
            (Reaches.step s3 (Reaches.step hs4 (Reaches.refl _))))
    · rw [hv] at hv'; cases hv'
      have hdrop := step_dropVal_plain (sigs := sigs) c (Task.freeCell a :: Task.popEnv :: rest)
        Val.gone (by simp) (by simp) (by simp) (by simp)
      exact Reaches.step s1 (Reaches.step hdrop (Reaches.step s3 (Reaches.step hs4 (Reaches.refl _))))
  exact ⟨c', hstepReach, h.pop henv rfl rfl rfl (exit_guard_e h.nodup hfree), rfl, rfl, rfl⟩

theorem exits_run_e (sigs : List Sig) :
    ∀ (σ : AState) (c : Config), SInvE σ [] c → (c.result.map Val.refs).getD [] = [] →
      ∃ cF : Config, Reaches sigs (c.withKs (exitsOf c.env)) (cF.withKs []) ∧ cF.env = [] ∧
        (∀ b, cF.mem b = none) ∧ cF.result = c.result ∧ cF.defers = c.defers
  | [], c, hI, hres => by
    have hk := hI.keys
    have henv : c.env = [] := by
      cases hc : c.env with
      | nil => rfl
      | cons e rest => rw [hc] at hk; simp at hk
    refine ⟨c, ?_, henv, fun b => ?_, rfl, rfl⟩
    · rw [henv]
      exact Reaches.refl _
    · have := hI.cells b
      rw [henv] at this
      simpa using this
  | (x, i) :: σ0, c, hI, hres => by
    have hk := hI.keys
    cases hc : c.env with
    | nil => rw [hc] at hk; simp at hk
    | cons e env0 =>
      obtain ⟨y, a⟩ := e
      rw [hc] at hk
      simp only [List.map_cons, List.cons.injEq] at hk
      obtain ⟨rfl, _⟩ := hk
      obtain ⟨c', hr, hI', he, hres', hde'⟩ := exit_scope_e sigs c (exitsOf env0) hI hc hres
        (fun y hy => by
          obtain ⟨t, ht, hyt⟩ := List.mem_flatMap.mp hy
          obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
          simp [Task.vars] at hyt)
        (by simp [loansConflict])
      obtain ⟨cF, hr2, he2, hm2, hres2, hde2⟩ := exits_run_e sigs σ0 c' hI'
        (by rw [hres']; exact hres)
      refine ⟨cF, ?_, he2, hm2, by rw [hres2, hres'], by rw [hde2, hde']⟩
      rw [he] at hr2
      exact Reaches.trans hr hr2

theorem liveRefs_nil_of_int {c : Config} {σ : AState} {L : List Var} (ex : Option Var)
    (hI : SInvE σ L c) (hres : (c.result.map Val.refs).getD [] = [])
    (hks : ∀ y ∈ c.ks.flatMap Task.vars, ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int) :
    c.liveRefs ex [] = [] := by
  apply List.eq_nil_iff_forall_not_mem.mpr
  intro p hp
  unfold Config.liveRefs at hp
  simp only [hres, List.append_nil, List.mem_flatMap, List.mem_filter] at hp
  obtain ⟨y, ⟨hym, _⟩, hp⟩ := hp
  obtain ⟨t, ht, hyt⟩ := hym
  obtain ⟨i, hi, hty⟩ := hks y (List.mem_flatMap.mpr ⟨t, ht, hyt⟩)
  cases henv : c.env.lookup y with
  | none => simp [henv] at hp
  | some a =>
    cases hmem : c.mem a with
    | none => simp [henv, hmem] at hp
    | some v =>
      simp only [henv, hmem] at hp
      obtain ⟨_, k, hk⟩ := hI.int_cell hi henv hty
      rw [hmem] at hk
      have hv : v = Val.int k := Option.some.inj hk
      subst hv
      simp [Val.refs] at hp

theorem cleanupOK_vars_eq : ∀ {s : Stmt}, s.cleanupOK = true → s.vars = s.cleanupVars := by
  intro s
  induction s with
  | skip => intro _; rfl
  | seq a b iha ihb =>
    intro h
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at h
    simp [Stmt.vars, Stmt.cleanupVars, iha h.1, ihb h.2]
  | assign target value =>
    intro h
    cases target <;> cases value <;> simp [Stmt.cleanupOK] at h
    simp [Stmt.vars, Stmt.cleanupVars, Place.root, Expr.vars]
  | _ => intro h; simp [Stmt.cleanupOK] at h

theorem run_cleanup_err (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (L : List Var) (c : Config) (rest : List Task),
      CleanOK σ s → SInvE σ L c → (c.result.map Val.refs).getD [] = [] →
      (∀ y ∈ rest.flatMap Task.vars, ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int) →
      ∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧
        SInvE σ L c' ∧ c'.env = c.env ∧ c'.result = c.result ∧ c'.defers = c.defers
  | .skip, σ, L, c, rest, _, hI, _, _ => by
    refine ⟨c, Reaches.single ?_, hI, rfl, rfl, rfl⟩
    exact step_run_skip sigs c rest
  | .seq a b, σ, L, c, rest, hclean, hI, hres, hrest => by
    obtain ⟨hok, hty⟩ := hclean
    simp only [Stmt.cleanupOK, Bool.and_eq_true] at hok
    have hca : CleanOK σ a := ⟨hok.1, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    have hcb : CleanOK σ b := ⟨hok.2, fun x hx => hty x (by
      simp [Stmt.cleanupVars, List.mem_append, hx])⟩
    have hrestA : ∀ y ∈ (Task.run b :: rest).flatMap Task.vars,
        ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int := by
      intro y hy
      simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
      rcases hy with hy | hy
      · have hvb : b.vars = b.cleanupVars := cleanupOK_vars_eq hok.2
        rw [hvb] at hy
        exact hcb.2 y hy
      · exact hrest y hy
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ :=
      run_cleanup_err sigs a σ L c (Task.run b :: rest) hca hI hres hrestA
    obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ :=
      run_cleanup_err sigs b σ L c1 rest hcb hI1 (by rw [hres1]; exact hres) hrest
    refine ⟨c2, ?_, hI2, by rw [he2, he1], by rw [hres2, hres1], by rw [hde2, hde1]⟩
    exact Reaches.step (step_run_seq sigs c rest a b) (Reaches.trans hr1 hr2)
  | .assign target value, σ, L, c, rest, hclean, hI, hres, hrest => by
    cases target with
    | var x =>
      cases value with
      | int n =>
        obtain ⟨_, hty⟩ := hclean
        have hxTy : ∃ i, σ.lookup x = some i ∧ i.ty = Ty.int :=
          hty x (by simp [Stmt.cleanupVars])
        obtain ⟨i, hxi, hity⟩ := hxTy
        obtain ⟨a, hea⟩ := hI.addr hxi
        obtain ⟨_, k, hk⟩ := hI.int_cell hxi hea hity
        have hksC1 : ∀ y ∈ (c.withKs rest).ks.flatMap Task.vars,
            ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int := by
          intro y hy
          simpa using hrest y hy
        have hlive : (c.withKs rest).liveRefs none [] = [] :=
          liveRefs_nil_of_int none (hI.withKs rest) (by simpa using hres) hksC1
        have hacc : accessRef (c.withKs rest) [] [] Mode.exclusive (.var x) =
            some ⟨a, []⟩ := by
          unfold accessRef resolve
          simp [hea, hlive, conflicts, ensure]
        have hstep : step sigs (c.withKs (Task.run (.assign (.var x) (.int n)) :: rest)) =
            some (c.withKs (Task.dropVal (Val.int k) :: Task.storeVal ⟨a, []⟩ (Val.int n) :: rest)) := by
          rw [step_run_assign_var]
          simp only [evalExpr, Option.bind_some]
          change ((accessRef (c.withKs rest) [] [] Mode.exclusive (.var x)).bind fun r =>
            ((c.mem.read r).bind fun old =>
              some ((c.withKs rest).withKs
                (Task.dropVal old :: Task.storeVal r (Val.int n) :: rest)))) = _
          rw [hacc]
          simp [Mem.read, hk, Val.refs, Val.getAt]
        have hwrite : c.mem.write ⟨a, []⟩ (Val.int n) = some (c.mem.set a (some (Val.int n))) := by
          simp [Mem.write, hk, Val.setAt]
        have hdrop := step_dropVal_plain (sigs := sigs) (c.withKs rest)
          (Task.storeVal ⟨a, []⟩ (Val.int n) :: rest) (Val.int k)
          (by simp) (by simp) (by simp) (by simp)
        have hstore := step_storeVal (sigs := sigs) (c.withKs rest) rest ⟨a, []⟩ (Val.int n)
          (c.mem.set a (some (Val.int n))) (by simpa using hwrite)
        have hdrop' : step sigs (c.withKs (Task.dropVal (Val.int k) ::
            Task.storeVal ⟨a, []⟩ (Val.int n) :: rest)) =
            some (c.withKs (Task.storeVal ⟨a, []⟩ (Val.int n) :: rest)) := by
          simpa [Config.withKs] using hdrop
        have hstore' : step sigs (c.withKs (Task.storeVal ⟨a, []⟩ (Val.int n) :: rest)) =
            some ((c.withMem (c.mem.set a (some (Val.int n)))).withKs rest) := by
          simpa [Config.withKs, Config.withMem] using hstore
        refine ⟨c.withMem (c.mem.set a (some (Val.int n))), ?_, ?_, rfl, rfl, rfl⟩
        · exact Reaches.step hstep (Reaches.step hdrop' (Reaches.step hstore' (Reaches.refl _)))
        · exact hI.writeInt hxi hea hity n
      | _ => simp [CleanOK, Stmt.cleanupOK] at hclean
    | _ => simp [CleanOK, Stmt.cleanupOK] at hclean
  | .letIn _ _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .cond _ _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .matchEnum _ _ _ _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .tryEnum _ _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .whileLoop _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .deferIn _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .errDeferIn _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .repeatN _ _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .consume _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean
  | .ret _, _, _, _, _, hclean, _, _, _ => by simp [CleanOK, Stmt.cleanupOK] at hclean

theorem run_cleanups_err (sigs : List Sig) :
    ∀ (ds : List (Bool × Stmt)) (σ : AState) (L : List Var) (c : Config) (rest : List Task),
      DefersInv σ ds → SInvE σ L c → (c.result.map Val.refs).getD [] = [] →
      (∀ y ∈ rest.flatMap Task.vars, ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int) →
      ∃ c', Reaches sigs (c.withKs ((ds.map fun e => Task.run e.2) ++ rest)) (c'.withKs rest) ∧
        SInvE σ L c' ∧ c'.env = c.env ∧ c'.result = c.result ∧ c'.defers = c.defers
  | [], σ, L, c, rest, _, hI, _, _ =>
    ⟨c, Reaches.refl _, hI, rfl, rfl, rfl⟩
  | e :: ds, σ, L, c, rest, hInv, hI, hres, hrest => by
    have he : CleanOK σ e.2 := hInv e (by simp)
    let rest' : List Task := (ds.map fun x => Task.run x.2) ++ rest
    have hrest' : ∀ y ∈ rest'.flatMap Task.vars, ∃ i, σ.lookup y = some i ∧ i.ty = Ty.int := by
      intro y hy
      simp only [rest', List.flatMap_append, List.mem_append] at hy
      rcases hy with hy | hy
      · obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
        obtain ⟨d, hd, rfl⟩ := List.mem_map.mp ht
        have hcleanD : CleanOK σ d.2 := hInv d (by simp [hd])
        have hdvars : d.2.vars = d.2.cleanupVars := cleanupOK_vars_eq hcleanD.1
        simp only [Task.vars] at hyt
        rw [hdvars] at hyt
        exact hcleanD.2 y hyt
      · exact hrest y hy
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ :=
      run_cleanup_err sigs e.2 σ L c rest' he hI hres hrest'
    have hInvTail : DefersInv σ ds := fun d hd => hInv d (by simp [hd])
    obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ :=
      run_cleanups_err sigs ds σ L c1 rest hInvTail hI1 (by rw [hres1]; exact hres) hrest
    refine ⟨c2, ?_, hI2, by rw [he2, he1], by rw [hres2, hres1], by rw [hde2, hde1]⟩
    have hr1' : Reaches sigs (c.withKs (((e :: ds).map fun x => Task.run x.2) ++ rest))
        (c1.withKs rest') := by
      simpa [rest', List.map_cons] using hr1
    exact Reaches.trans hr1' hr2

end MosaicCore
