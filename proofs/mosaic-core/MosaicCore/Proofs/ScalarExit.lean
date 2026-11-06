import MosaicCore.Proofs.ScalarStmt

namespace MosaicCore

theorem exit_guard {σ0 : AState} {i : VarInfo} {x : Var} {L : List Var}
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

theorem exit_scope_s (sigs : List Sig) {σ0 : AState} {i : VarInfo} {x : Var} {a : Addr}
    {env0 : List (Var × Addr)} {L : List Var} (c : Config) (rest : List Task)
    (h : SInv ((x, i) :: σ0) L c) (henv : c.env = (x, a) :: env0) (hres : (c.result.map Val.refs).getD [] = [])
    (hrest : ∀ y ∈ rest.flatMap Task.vars, y ∈ L)
    (hfree : loansConflict ((x, i) :: σ0) L [] Mode.exclusive [⟨Root.frame x, []⟩] none = false) :
    ∃ c', Reaches sigs (c.withKs (Task.exitScope a :: rest)) (c'.withKs rest) ∧ SInv σ0 L c' ∧
      c'.env = env0 ∧ c'.result = c.result ∧ c'.defers = c.defers := by
  have hea : c.env.lookup x = some a := by simp [henv, List.lookup]
  have hia : ((x, i) :: σ0).lookup x = some i := by simp [List.lookup]
  obtain ⟨_, hk⟩ := h.vals x i a hia hea
  have hcell : (c.mem a).isSome = true := (h.cells a).mpr (by simp [henv])
  obtain ⟨v, hv⟩ := Option.isSome_iff_exists.mp hcell
  have hplain : (∀ l r, v ≠ Val.pair l r) ∧ ∀ b, v ≠ Val.box b := by
    rcases hk with ⟨_, k, hk⟩ | ⟨m, r, _, hk⟩
    · rw [hv] at hk
      cases hk
      simp
    · rw [hv] at hk
      cases hk
      cases m <;> simp [Mode.handle]
  have hvar : ∀ t p, v ≠ Val.variant t p := by
    rcases hk with ⟨_, k, hk⟩ | ⟨m, r, _, hk⟩
    · rw [hv] at hk
      cases hk
      simp
    · rw [hv] at hk
      cases hk
      cases m <;> simp [Mode.handle]
  have hresv : ∀ a, v ≠ Val.res a := by
    rcases hk with ⟨_, k, hk⟩ | ⟨m, r, _, hk⟩
    · rw [hv] at hk
      cases hk
      simp
    · rw [hv] at hk
      cases hk
      cases m <;> simp [Mode.handle]
  have s1 := step_exitScope (sigs := sigs) c rest a v hv
  have s2 := step_dropVal_plain (sigs := sigs) c (Task.freeCell a :: Task.popEnv :: rest) v
    hplain.1 hplain.2 hvar hresv
  have hno : conflicts ((c.withKs (Task.popEnv :: rest)).liveRefs none []) Mode.exclusive
      ⟨a, []⟩ = false := by
    have := liveRefs_no_conflict (c := c.withKs (Task.popEnv :: rest)) (σ := (x, i) :: σ0)
      (live := L) h.injective h.cover.toCover hres (Cover.nil _ []) (p := Place.var x) hea
      Mode.exclusive none [] (fun y hy => hrest y (by simpa [Task.vars] using hy)) hfree
    simpa [Place.flatPath] using this
  have s3 : step sigs (c.withKs (Task.freeCell a :: Task.popEnv :: rest)) =
      some ((c.withKs (Task.popEnv :: rest)).withMem (c.mem.set a none)) := by
    rw [step_freeCell]
    have hno' := hno
    simp only [Config.withKs] at hno'
    simp [releaseCell, hv, hno', ensure, Config.withKs, Config.withMem]
  have s4 := step_popEnv (sigs := sigs) ((c.withKs (Task.popEnv :: rest)).withMem (c.mem.set a none))
    rest
  let c' : Config := (c.withMem (c.mem.set a none)).withEnv env0
  refine ⟨c', Reaches.step s1 (Reaches.step s2 (Reaches.step s3 (Reaches.step ?_ (Reaches.refl _)))),
    ?_, rfl, rfl, rfl⟩
  · simpa [Config.withKs, Config.withMem, Config.withEnv, henv, c'] using s4
  · exact h.pop henv rfl rfl rfl (exit_guard h.nodup hfree)

end MosaicCore
