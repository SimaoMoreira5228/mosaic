import MosaicCore.Proofs.ScalarTryRun
import MosaicCore.Proofs.TryDefer

namespace MosaicCore

theorem run_skip_e (sigs : List Sig) (E : List Var) (σ : AState) (live : List Var) :
    SRunE sigs E σ σ live .skip := by
  intro c rest hI hres hdef hrest hE
  refine ⟨c, Or.inl ⟨?_, ?_, ?_, rfl, rfl, rfl, hE⟩⟩
  · exact Reaches.single (step_run_skip sigs c rest)
  · simpa [Stmt.vars] using hI
  · simpa using hdef

theorem run_seq_e (sigs : List Sig) (E : List Var) (σ σ1 σ' : AState) (live : List Var)
    (a b : Stmt) (ha : SRunE sigs E σ σ1 (b.vars ++ live) a)
    (hb : SRunE sigs E σ1 σ' live b) :
    SRunE sigs E σ σ' live (.seq a b) := by
  intro c rest hI hres hdef hrest hE
  have hI' : SInvE σ (a.vars ++ (b.vars ++ live)) c := by
    simpa [Stmt.vars, List.append_assoc] using hI
  have hrestA : ∀ y ∈ (Task.run b :: rest).flatMap Task.vars, y ∈ b.vars ++ live := by
    intro y hy
    simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
    rcases hy with hy | hy
    · exact List.mem_append.mpr (Or.inl hy)
    · exact List.mem_append.mpr (Or.inr (hrest y hy))
  obtain ⟨c1, hout⟩ := ha c (Task.run b :: rest) hI' hres hdef hrestA hE
  rcases hout with
    ⟨hr1, hI1, hdef1, he1, hres1, hde1, hE1⟩ |
    ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
  · obtain ⟨c2, hout2⟩ := hb c1 rest hI1 (by rw [hres1]; exact hres) hdef1 hrest hE1
    rcases hout2 with
      ⟨hr2, hI2, hdef2, he2, hres2, hde2, hE2⟩ |
      ⟨q, hrQ, heQ, hmemQ, hdefQ, hresQ⟩
    · refine ⟨c2, Or.inl ⟨?_, hI2, hdef2, by rw [he2, he1], by rw [hres2, hres1],
        by rw [hde2, hde1], hE2⟩⟩
      exact Reaches.step (step_run_seq sigs c rest a b) (Reaches.trans hr1 hr2)
    · refine ⟨c2, Or.inr ⟨q, ?_, heQ, hmemQ, hdefQ, hresQ⟩⟩
      exact Reaches.step (step_run_seq sigs c rest a b) (Reaches.trans hr1 hrQ)
  · refine ⟨c1, Or.inr ⟨p, ?_, heP, hmemP, hdefP, hresP⟩⟩
    exact Reaches.step (step_run_seq sigs c rest a b) hrP

theorem run_assign_var_e (sigs : List Sig) (E : List Var) (σ σ' : AState) (live : List Var)
    (x : Var) (value : Expr) (hxNotE : x ∉ E) (hvalSc : value.scalarTry E = true)
    (h : checkAssign sigs σ live (.var x) value = .ok σ') :
    SRunE sigs E σ σ' live (.assign (.var x) value) := by
  intro c rest hI hres hdef hrest hE
  obtain ⟨t, i, ht, hti, hity, hfree, hσ'⟩ := assign_var_full h
  have hI0 : SInvE σ (value.vars ++ (x :: live)) c := by
    refine hI.mono ?_
    intro y hy
    simp only [Stmt.vars, Place.root, List.mem_append, List.mem_cons] at hy ⊢
    rcases hy with hy | hy | hy
    · exact Or.inl (Or.inr hy)
    · exact Or.inl (Or.inl hy)
    · exact Or.inr hy
  obtain ⟨hst, hval⟩ := scalar_eval_e sigs (E := E) (c := c.withKs rest)
    (live := x :: live) (held := []) hres hE [x] value t hvalSc (hI0.withKs rest) (by
      intro y hy
      change y ∈ rest.flatMap Task.vars ++ [x] at hy
      simp only [List.mem_append, List.mem_singleton] at hy
      rcases hy with hy | rfl
      · exact List.mem_cons_of_mem _ (hrest y hy)
      · exact List.mem_cons_self) ht
  obtain ⟨v, hev, hsv⟩ := hval
  rw [hst] at hti hfree
  obtain ⟨a, hea⟩ := hI.addr hti
  have hIl : SInvE σ live c := by
    refine hI.mono ?_
    intro y hy
    exact List.mem_append.mpr (Or.inr hy)
  have hkind : (i.ty = Ty.int ∧ ∃ k, v = Val.int k) ∨
      (i.ty = Ty.enum Ty.int Ty.int ∧ ∃ (tag : Bool) (p : Int), v = Val.variant tag (Val.int p)) ∨
      (∃ (m : Mode) (r : Ref), i.ty = m.refTy ∧ v = m.handle r ∧
        CoverT (c.withMem (c.mem.set a (some v)))
          (σ.update x fun j => { j with init := Init.avail, loans := loansFor i.ty t.loans })
          [(m, r)] (loansFor i.ty t.loans)) := by
    rcases hsv with ⟨htv, k, rfl⟩ | ⟨m, r, htv, rfl, hc⟩ | ⟨htv, tag, p, rfl⟩
    · exact Or.inl ⟨by rw [hity]; exact htv, k, rfl⟩
    · refine Or.inr (Or.inr ⟨m, r, by rw [hity]; exact htv, rfl, ?_⟩)
      have hl : loansFor i.ty t.loans = t.loans := by
        rw [hity, htv]
        cases m <;> simp [loansFor, Ty.hasBorrow, Mode.refTy]
      rw [hl]
      apply hc.transport (fun _ _ hz => hz)
      intro z j hz hjt
      rw [update_lookup, hz]
      by_cases hzx : z = x
      · subst hzx
        exact ⟨{ j with init := Init.avail, loans := t.loans }, by simp, hjt⟩
      · exact ⟨j, by simp [hzx], hjt⟩
    · exfalso
      have htiEnum : i.ty = Ty.enum Ty.int Ty.int := hity.trans htv
      exact hxNotE (hE x i hti htiEnum)
  have hc : Cover (c.withKs rest) v.refs t.loans := by
    rcases hsv with ⟨_, k, rfl⟩ | ⟨m, r, _, rfl, hc⟩ | ⟨htv, tag, p, rfl⟩
    · exact Cover.nil _ _
    · cases m <;> simpa [Val.refs, Mode.handle] using hc.toCover
    · exfalso
      have htiEnum : i.ty = Ty.enum Ty.int Ty.int := hity.trans htv
      exact hxNotE (hE x i hti htiEnum)
  have hacc : accessRef (c.withKs rest) [] v.refs Mode.exclusive (.var x) = some ⟨a, []⟩ := by
    have := accessRef_flat_live (c := c.withKs rest) (σ := σ) (live := live) hIl.injective
      hIl.cover.toCover hres hc (p := Place.var x) rfl hea Mode.exclusive []
      (fun y hy => hrest y (by simpa using hy))
      (by simpa [Place.flatPath, Place.root] using hfree)
    simpa [Place.flatPath] using this
  have hold : ∃ old, c.mem a = some old ∧ (∀ l r, old ≠ Val.pair l r) ∧
      (∀ b, old ≠ Val.box b) ∧ (∀ t p, old ≠ Val.variant t p) ∧
      ∀ z, old ≠ Val.res z := by
    rcases hsv with ⟨htv, k, rfl⟩ | ⟨m, r, htv, rfl, _⟩ | ⟨htv, tag, p, rfl⟩
    · have hi : i.ty = Ty.int := by rw [hity]; exact htv
      obtain ⟨_, k', hk'⟩ := hI.int_cell hti hea hi
      exact ⟨Val.int k', hk', by simp, by simp, by simp, by simp⟩
    · have hi : i.ty = m.refTy := by rw [hity]; exact htv
      obtain ⟨_, r', hk'⟩ := hI.borrow_cell hti hea hi
      cases m <;> exact ⟨_, hk', by simp [Mode.handle], by simp [Mode.handle],
        by simp [Mode.handle], by simp [Mode.handle]⟩
    · exfalso
      have htiEnum : i.ty = Ty.enum Ty.int Ty.int := hity.trans htv
      exact hxNotE (hE x i hti htiEnum)
  obtain ⟨old, hold, hp1, hp2, hp3, hp4⟩ := hold
  have hm : c.mem.write ⟨a, []⟩ v = some (c.mem.set a (some v)) := by
    simp [Mem.write, hold, Val.setAt]
  have s1 : step sigs (c.withKs (Task.run (.assign (.var x) value) :: rest)) =
      some (c.withKs (Task.dropVal old :: Task.storeVal ⟨a, []⟩ v :: rest)) := by
    rw [step_run_assign_var, hev]
    simp only [Option.bind_some]
    change ((accessRef (c.withKs rest) [] v.refs Mode.exclusive (.var x)).bind fun r =>
      ((c.mem.read r).bind fun old =>
        some ((c.withKs rest).withKs
          (Task.dropVal old :: Task.storeVal r v :: rest)))) = _
    rw [hacc]
    simp [Mem.read, hold, Val.getAt, Val.refs]
  have s2 := step_dropVal_plain (sigs := sigs) c (Task.storeVal ⟨a, []⟩ v :: rest) old hp1 hp2 hp3 hp4
  have s3 := step_storeVal (sigs := sigs) c rest ⟨a, []⟩ v _ hm
  have hdef' : DefersInv σ' (c.withMem (c.mem.set a (some v))).defers := by
    exact hdef.transfer (checkAssign_types sigs σ σ' live (.var x) value h)
  have hE' : ∀ y j, σ'.lookup y = some j → j.ty = Ty.enum Ty.int Ty.int → y ∈ E := by
    intro y j hy htye
    have hσeq : σ' = σ.update x (fun j => { j with init := Init.avail, loans := loansFor i.ty t.loans }) := by
      rw [hσ', hst]
    rw [hσeq] at hy
    rw [update_lookup] at hy
    obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hy
    by_cases hyx : y = x
    · subst y
      rw [hti] at hj0
      cases hj0
      simp only [ite_true] at hjj
      have hjty : j.ty = i.ty := by rw [← hjj]
      have hityEnum : i.ty = Ty.enum Ty.int Ty.int := by
        rw [← hjty]
        exact htye
      exact absurd (hE x i hti hityEnum) hxNotE
    · simp only [hyx, ite_false] at hjj
      have hjty : j0.ty = j.ty := by rw [hjj]
      exact hE y j0 hj0 (hjty.trans htye)
  refine ⟨c.withMem (c.mem.set a (some v)), Or.inl ⟨?_, ?_, hdef', rfl, ?_, rfl, hE'⟩⟩
  · exact Reaches.step s1 (Reaches.step s2 (Reaches.step s3 (Reaches.refl _)))
  · rw [hσ', hst]
    exact hIl.assign (w := v) hti hea (loansFor i.ty t.loans) rfl rfl rfl hkind
  · rfl

theorem run_assign_deref_e (sigs : List Sig) (E : List Var) (σ σ' : AState) (live : List Var)
    (x : Var) (value : Expr) (hvalSc : value.scalarTry E = true)
    (h : checkAssign sigs σ live (.deref (.var x)) value = .ok σ') :
    SRunE sigs E σ σ' live (.assign (.deref (.var x)) value) := by
  intro c rest hI hres hdef hrest hE
  obtain ⟨t, info, ht, ha, hty, hw, hfree, hresult⟩ := assign_deref_full h
  have hI0 : SInvE σ (value.vars ++ (x :: live)) c := by
    refine hI.mono ?_
    intro y hy
    simp only [Stmt.vars, Place.root, List.mem_append, List.mem_cons] at hy ⊢
    rcases hy with hy | hy | hy
    · exact Or.inl (Or.inr hy)
    · exact Or.inl (Or.inl hy)
    · exact Or.inr hy
  obtain ⟨hst, hval⟩ := scalar_eval_e sigs (E := E) (c := c.withKs rest)
    (live := x :: live) (held := []) hres hE [x] value t hvalSc (hI0.withKs rest) (by
      intro y hy
      change y ∈ rest.flatMap Task.vars ++ [x] at hy
      simp only [List.mem_append, List.mem_singleton] at hy
      rcases hy with hy | rfl
      · exact List.mem_cons_of_mem _ (hrest y hy)
      · exact List.mem_cons_self) ht
  obtain ⟨v, hev, hsv⟩ := hval
  rw [hst] at ha hfree hresult
  have hx : x ∈ (Stmt.assign (.deref (.var x)) value).vars ++ live := by
    simp [Stmt.vars, Place.root]
  obtain ⟨hroot, hdir, hity, i, m, tr, ar, z, j, old, hi, hmty, hea, hmem, hcov, hp,
    hz, hj, hjt, hold, hlocs, _⟩ := deref_setup_e hI hx ha
  have htInt : t.ty = Ty.int := by rw [← hty]; exact hity
  have hv : ∃ k, v = Val.int k := by
    rcases hsv with ⟨_, k, rfl⟩ | ⟨m', r, htv, _, _⟩ | ⟨htv, tag, p, rfl⟩
    · exact ⟨k, rfl⟩
    · rw [htInt] at htv
      cases m' <;> simp [Mode.refTy] at htv
    · rw [htInt] at htv
      cases htv
  obtain ⟨k, rfl⟩ := hv
  have hσ' : σ' = σ := hresult hdir
  subst σ'
  have hIl : SInvE σ live c := by
    refine hI.mono ?_
    intro y hy
    exact List.mem_append.mpr (Or.inr hy)
  rw [hdir, hroot, hlocs] at hfree
  have hIlRest := hIl.withKs rest
  have hacc := access_deref hIlRest.injective hIlRest.cover hres hi hmty hea hmem hcov
    Mode.exclusive [] t.loans (by
      intro y hy
      exact hrest y (by simpa using hy)) (by simpa using hfree)
  have hwrite : c.mem.write tr (Val.int k) = some (c.mem.set tr.addr (some (Val.int k))) := by
    simp [Mem.write, hp, hold, Val.setAt]
  have s1 : step sigs (c.withKs (Task.run (.assign (.deref (.var x)) value) :: rest)) =
      some (c.withKs (Task.dropVal (Val.int old) :: Task.storeVal tr (Val.int k) :: rest)) := by
    change (evalExpr sigs (c.withKs rest) [x] [] value).bind _ = _
    rw [hev]
    simp only [Config.withKs] at hacc
    simp [hacc, Mem.read, hp, hold, Val.getAt, Config.withKs, Config.withMN, Val.refs]
  have s2 := step_dropVal_plain (sigs := sigs) c (Task.storeVal tr (Val.int k) :: rest)
    (Val.int old) (by simp) (by simp) (by simp) (by simp)
  have s3 := step_storeVal (sigs := sigs) c rest tr (Val.int k) _ hwrite
  refine ⟨c.withMem (c.mem.set tr.addr (some (Val.int k))),
    Or.inl ⟨?_, ?_, hdef, rfl, rfl, rfl, hE⟩⟩
  · exact Reaches.step s1 (Reaches.step s2 (Reaches.step s3 (Reaches.refl _)))
  · exact hIl.writeInt hj hz hjt k

theorem run_let_e (sigs : List Sig) (E : List Var) (σ σ' : AState) (live : List Var)
    (x : Var) (init : Expr) (body : Stmt) (Ebody : List Var)
    (hEbodyEq : Ebody = if init.variantLike then x :: E else E)
    (hInitSc : init.scalarTry E = true)
    (hbody : ∀ σb σ1, checkStmt sigs σb live body = .ok σ1 →
      SRunE sigs Ebody σb σ1 live body)
    (h : checkStmt sigs σ live (.letIn x init body) = .ok σ') :
    SRunE sigs E σ σ' live (.letIn x init body) := by
  intro c rest hI hres hdef hrest hE
  obtain ⟨hnone, t, ht, σb, hb, hexit⟩ := letIn_inv h
  have hxσ : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnone)
  have hxe : x ∉ c.env.map Prod.fst := hI.keys_fresh hxσ
  have hvars : ∀ y ∈ init.vars, y ∈ (Stmt.letIn x init body).vars ++ live := fun y hy => by
    simp [Stmt.vars, hy]
  have heval := scalar_eval_e sigs (E := E) (c := c.withKs (Task.run body :: rest))
    (live := body.vars ++ live) (held := []) hres hE [] init t hInitSc (by
      apply SInvE.mono ((hI.withKs _).add_fresh hxσ) ?_
      intro y hy
      simp only [List.mem_cons]
      simp only [List.mem_append] at hy
      rcases hy with hy | hy | hy
      · exact Or.inr (hvars y hy)
      · simp only [Stmt.vars, List.mem_append, List.mem_filter, bne_iff_ne, ne_eq]
        by_cases hyx : y = x
        · exact Or.inl hyx
        · exact Or.inr (Or.inl (Or.inr ⟨hy, hyx⟩))
      · exact Or.inr (List.mem_append.mpr (Or.inr hy)))
    (by
      intro y hy
      change y ∈ (Task.run body :: rest).flatMap Task.vars ++ [] at hy
      simp only [List.append_nil, List.flatMap_cons, Task.vars, List.mem_append] at hy
      rcases hy with hy | hy
      · exact List.mem_append.mpr (Or.inl hy)
      · exact List.mem_append.mpr (Or.inr (hrest y hy))) ht
  have hst := heval.state
  have hshape := heval.shape
  obtain ⟨v, hev, hsv⟩ := heval.value
  rw [hst] at hb
  have s1 := step_run_let sigs c rest x init body v hev
  let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
  let c1 : Config := (c.withMN (c.mem.set c.next (some v)) (c.next + 1)).withEnv
    ((x, c.next) :: c.env)
  have hpush : SInvE ((x, entry) :: σ) (body.vars ++ live) c1 := by
    refine SInvE.push (c := c) (c1 := c1) (v := v) hI hxσ entry rfl rfl rfl rfl ?_ ?_
    · rcases hsv with ⟨hty, k, rfl⟩ | ⟨m, r, hty, rfl, hc⟩ | ⟨hty, tag, p, rfl⟩
      · exact Or.inl ⟨hty, k, rfl⟩
      · refine Or.inr (Or.inr ⟨m, r, hty, rfl, ?_⟩)
        have hl : loansFor t.ty t.loans = t.loans := by
          rw [hty]
          cases m <;> simp [loansFor, Ty.hasBorrow, Mode.refTy]
        change CoverT c1 ((x, entry) :: σ) [(m, r)] (loansFor t.ty t.loans)
        rw [hl]
        apply hc.of_lookup
        · intro z b hz
          have hzx : z ≠ x := fun e => hxe (e ▸ key_of_lookup _ _ _ hz)
          show List.lookup z ((x, c.next) :: c.env) = some b
          rw [lookup_cons_ne x z _ _ hzx]
          exact hz
        · intro z j hz
          have hzx : z ≠ x := fun e => hxσ (e ▸ key_of_lookup _ _ _ hz)
          rw [lookup_cons_ne x z _ _ hzx]
          exact hz
      · exact Or.inr (Or.inl ⟨hty, tag, p, rfl⟩)
    · intro y hy
      by_cases hyx : y = x
      · exact Or.inl hyx
      · refine Or.inr ?_
        rcases List.mem_append.mp hy with hyb | hyl
        · refine List.mem_append.mpr (Or.inl ?_)
          simp only [Stmt.vars, List.mem_append, List.mem_filter, bne_iff_ne, ne_eq]
          exact Or.inr ⟨hyb, hyx⟩
        · exact List.mem_append.mpr (Or.inr hyl)
  have hdef1 : DefersInv ((x, entry) :: σ) c1.defers := by
    change DefersInv ((x, entry) :: σ) c.defers
    apply hdef.transfer
    intro y j hy
    have hyx : y ≠ x := fun e => hxσ (e ▸ key_of_lookup _ _ _ hy)
    refine ⟨j, ?_, rfl⟩
    rw [lookup_cons_ne x y _ _ hyx]
    exact hy
  have hEbodyIn : ∀ y j, ((x, entry) :: σ).lookup y = some j →
      j.ty = Ty.enum Ty.int Ty.int → y ∈ Ebody := by
    intro y j hy htye
    by_cases hvarlike : init.variantLike = true
    · have hEb : Ebody = x :: E := by simp [hEbodyEq, hvarlike]
      rw [hEb]
      by_cases hyx : y = x
      · subst y
        exact List.mem_cons.mpr (Or.inl rfl)
      · rw [lookup_cons_ne x y _ _ hyx] at hy
        exact List.mem_cons.mpr (Or.inr (hE y j hy htye))
    · have hvarlikeF : init.variantLike = false := by
        cases hv : init.variantLike with
        | false => rfl
        | true => exact absurd hv hvarlike
      have hEb : Ebody = E := by simp [hEbodyEq, hvarlikeF]
      rw [hEb]
      by_cases hyx : y = x
      · subst y
        simp only [List.lookup, beq_self_eq_true, ite_true, Option.some.injEq] at hy
        subst hy
        have htEnum : t.ty = Ty.enum Ty.int Ty.int := htye
        have := hshape htEnum
        rw [hvarlikeF] at this
        cases this
      · rw [lookup_cons_ne x y _ _ hyx] at hy
        exact hE y j hy htye
  have hrestBody : ∀ y ∈ (Task.exitScope c.next :: rest).flatMap Task.vars, y ∈ live := by
    intro y hy
    simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
    rcases hy with hy | hy
    · simp at hy
    · exact hrest y hy
  have hres1 : (c1.result.map Val.refs).getD [] = [] := by simpa [c1] using hres
  obtain ⟨c3, hout3⟩ := hbody ((x, entry) :: σ) σb hb c1
    (Task.exitScope c.next :: rest) hpush hres1 hdef1 hrestBody hEbodyIn
  rcases hout3 with
    ⟨hr3, hI3, hdef3, he3, hres3, hde3, hEbodyOut⟩ |
    ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
  · have henv3 : c3.env = (x, c.next) :: c.env := by simpa [c1] using he3
    cases σb with
    | nil =>
      have hk := hI3.keys
      rw [henv3] at hk
      simp at hk
    | cons e σ0 =>
      obtain ⟨y1, info0⟩ := e
      have hk := hI3.keys
      rw [henv3] at hk
      simp only [List.map_cons, List.cons.injEq] at hk
      obtain ⟨hy1, _⟩ := hk
      subst y1
      have hN3 : NodupKeys ((x, info0) :: σ0) := hI3.nodup
      obtain ⟨c4, hr4, hI4, he4, hres4, hde4⟩ :=
        exit_scope_e sigs c3 rest hI3 henv3
          (by rw [hres3]; exact hres) hrest (exitVar_free hexit)
      obtain ⟨infoE, _, _, hσ'filter⟩ := exitVar_inv hexit
      have hσ'eq : σ' = σ0 := by
        rw [hσ'filter]
        exact filter_head hN3
      have hI4' : SInvE σ' live c4 := by
        rw [hσ'eq]
        exact hI4
      have hdefOut : DefersInv σ' c4.defers := by
        rw [hde4, hde3]
        exact hdef.transfer (checkStmt_types sigs (.letIn x init body) σ live σ' h)
      have hEout : ∀ y j, σ'.lookup y = some j →
          j.ty = Ty.enum Ty.int Ty.int → y ∈ E := by
        intro y j hy htye
        rw [hσ'filter] at hy
        obtain ⟨hyb, hyne⟩ := filter_lookup hy
        have hmem := hEbodyOut y j hyb htye
        by_cases hvarlike : init.variantLike = true
        · have hEb : Ebody = x :: E := by simp [hEbodyEq, hvarlike]
          rw [hEb] at hmem
          rcases List.mem_cons.mp hmem with hxy | hyE
          · exact absurd hxy hyne
          · exact hyE
        · have hvarlikeF : init.variantLike = false := by
            cases hv : init.variantLike with
        | false => rfl
        | true => exact absurd hv hvarlike
          have hEb : Ebody = E := by simp [hEbodyEq, hvarlikeF]
          simpa [hEb] using hmem
      have hres4' : c4.result = c.result := by
        simpa [c1] using hres4.trans hres3
      refine ⟨c4, Or.inl ⟨?_, hI4', hdefOut, he4, hres4', ?_, hEout⟩⟩
      · exact Reaches.step s1 (Reaches.trans hr3 hr4)
      · rw [hde4, hde3]
        rfl
  · refine ⟨c3, Or.inr ⟨p, ?_, heP, hmemP, hdefP, hresP⟩⟩
    exact Reaches.step s1 hrP

theorem SInvE.add_cleanup {σ : AState} {live live0 : List Var} {c : Config}
    {s : Stmt} (h : SInvE σ live0 c) (hclean : CleanOK σ s)
    (hlive : live = s.vars ++ live0) : SInvE σ live c := by
  subst hlive
  refine ⟨h.keys, h.nodup, h.addrs, h.vals, ?_, h.cells, h.fresh⟩
  intro y hy a v hlk hv
  rw [List.mem_append] at hy
  rcases hy with hyS | hy0
  · have hyc : y ∈ s.cleanupVars := by
      rw [← cleanupOK_vars_eq hclean.1]
      exact hyS
    obtain ⟨j, hj, hty⟩ := hclean.2 y hyc
    obtain ⟨i, hi⟩ := h.info hlk
    have hij : i = j := lookup_unique σ y i j hi hj
    subst hij
    obtain ⟨_, k, hk⟩ := h.int_cell hi hlk hty
    have hvint : v = Val.int k := by rw [hv] at hk; exact Option.some.inj hk
    rw [hvint]
    exact CoverT.nil c σ _
  · exact h.cover y hy0 a v hlk hv

theorem run_defer_e (sigs : List Sig) (E : List Var) (σ : AState) (live : List Var)
    (cleanup body : Stmt) (err : Bool)
    (hcleanOK : cleanup.cleanupOK = true)
    (hcleanSc : cleanup.scalarTry E = true)
    (hbodyCheck : checkStmt sigs σ live body = .ok σ)
    (hcleanCheck : checkStmt sigs σ live cleanup = .ok σ)
    (hbodyRun : SRunE sigs E σ σ live body)
    (hcleanRun : SRunE sigs E σ σ live cleanup) :
    SRunE sigs E σ σ live
      (if err then .errDeferIn cleanup body else .deferIn cleanup body) := by
  intro c rest hI hres hdef hrest hE
  have hI0 : SInvE σ ((cleanup.vars ++ body.vars) ++ live) c := by
    cases err <;> simpa [Stmt.vars] using hI
  have hIbody0 : SInvE σ (body.vars ++ live) c := by
    refine hI0.mono ?_
    intro y hy
    rw [List.mem_append] at hy
    rw [List.mem_append, List.mem_append]
    rcases hy with hb | hl
    · exact Or.inl (Or.inr hb)
    · exact Or.inr hl
  let c1 : Config := { c with defers := (err, cleanup) :: c.defers }
  have hIbody1 : SInvE σ (body.vars ++ live) c1 :=
    SInvE.withConfig (c := c) (c' := c1) hIbody0 rfl rfl rfl
  have hClean : CleanOK σ cleanup := CleanOK.of_check sigs cleanup σ σ live hcleanOK hcleanCheck
  have hdefBody : DefersInv σ c1.defers := DefersInv.cons hClean hdef
  have hres1 : (c1.result.map Val.refs).getD [] = [] := by simpa [c1] using hres
  have hrestBody : ∀ y ∈ (Task.endDefer err :: rest).flatMap Task.vars, y ∈ live := by
    intro y hy
    simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
    rcases hy with hy | hy
    · simp at hy
    · exact hrest y hy
  have hstep : step sigs (c.withKs
      (Task.run (if err then Stmt.errDeferIn cleanup body else Stmt.deferIn cleanup body) :: rest)) =
      some (c1.withKs (Task.run body :: Task.endDefer err :: rest)) :=
    step_defer sigs c rest cleanup body err
  obtain ⟨c3b, hout3⟩ := hbodyRun c1 (Task.endDefer err :: rest) hIbody1 hres1 hdefBody
    hrestBody hE
  rcases hout3 with
    ⟨hr3, hI3, hdef3, he3, hres3, hde3, hE3⟩ |
    ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
  · have hdef3' : c3b.defers = (err, cleanup) :: c.defers := by
      rw [hde3]
    let c4base : Config := { c3b with defers := c.defers }
    have hend := step_endDefer sigs c3b rest err cleanup c.defers hdef3'
    have hI4base : SInvE σ live c4base :=
      SInvE.withConfig (c := c3b) (c' := c4base) hI3 rfl rfl rfl
    have hres4base : (c4base.result.map Val.refs).getD [] = [] := by
      rw [show c4base.result = c3b.result from rfl, hres3]
      exact hres
    have hdef4base : DefersInv σ c4base.defers := by
      simpa [c4base] using hdef
    cases err with
    | false =>
      have hend' : step sigs (c3b.withKs (Task.endDefer false :: rest)) =
          some (c4base.withKs (Task.run cleanup :: rest)) := by
        simpa [c4base, Config.withKs] using hend
      have hI4clean : SInvE σ (cleanup.vars ++ live) c4base :=
        SInvE.add_cleanup (s := cleanup) hI4base hClean rfl
      obtain ⟨c5, hout5⟩ := hcleanRun c4base rest hI4clean
        (by simpa using hres4base) hdef4base hrest hE
      rcases hout5 with
        ⟨hr5, hI5, hdef5, he5, hres5, hde5, hE5⟩ |
        ⟨q, hrQ, heQ, hmemQ, hdefQ, hresQ⟩
      · have henv5 : c5.env = c.env := by
          rw [he5]
          show c4base.env = c.env
          rw [show c4base.env = c3b.env from rfl, he3]
        have hres5' : c5.result = c.result := by
          rw [hres5]
          show c4base.result = c.result
          rw [show c4base.result = c3b.result from rfl, hres3]
        have hde5' : c5.defers = c.defers := by
          rw [hde5]
        refine ⟨c5, Or.inl ⟨?_, hI5, hdef5, henv5, hres5', hde5', hE5⟩⟩
        exact Reaches.step hstep (Reaches.trans hr3 (Reaches.step hend' hr5))
      · refine ⟨c5, Or.inr ⟨q, ?_, heQ, hmemQ, hdefQ, hresQ⟩⟩
        exact Reaches.step hstep (Reaches.trans hr3 (Reaches.step hend' hrQ))
    | true =>
      have hend' : step sigs (c3b.withKs (Task.endDefer true :: rest)) =
          some (c4base.withKs rest) := by
        simpa [c4base, Config.withKs] using hend
      refine ⟨c4base, Or.inl ⟨?_, ?_, hdef4base, ?_, ?_, rfl, hE3⟩⟩
      · exact Reaches.step hstep (Reaches.trans hr3 (Reaches.single hend'))
      · simpa [c4base] using hI4base
      · rw [show c4base.env = c3b.env from rfl, he3]
      · rw [show c4base.result = c3b.result from rfl, hres3]
  · refine ⟨c3b, Or.inr ⟨p, ?_, heP, hmemP, hdefP, hresP⟩⟩
    exact Reaches.step hstep hrP

theorem run_repeat_e (sigs : List Sig) (E : List Var) (live : List Var) (body : Stmt)
    (hbody : ∀ σ1 σ2, checkStmt sigs σ1 (body.vars ++ live) body = .ok σ2 →
      SRunE sigs E σ1 σ2 (body.vars ++ live) body) :
    ∀ (n : Nat) (σ σ' : AState), checkStmt sigs σ live (.repeatN n body) = .ok σ' →
      SRunE sigs E σ σ' live (.repeatN n body)
  | 0, σ, σ', h => by
    have hσ' : σ' = σ := repeat_zero_inv h
    subst σ'
    intro c rest hI hres hdef hrest hE
    refine ⟨c, Or.inl ⟨?_, ?_, ?_, rfl, rfl, rfl, hE⟩⟩
    · exact Reaches.single (step_run_repeat_zero sigs c rest body)
    · refine hI.mono ?_
      intro y hy
      exact List.mem_append.mpr (Or.inr hy)
    · simpa using hdef
  | n + 1, σ, σ', h => by
    obtain ⟨σ1, h1, h2⟩ := repeat_succ_inv h
    intro c rest hI hres hdef hrest hE
    have hs : (Stmt.repeatN (n + 1) body).vars = body.vars := rfl
    have hI1 : SInvE σ (body.vars ++ (body.vars ++ live)) c := by
      refine hI.mono ?_
      intro y hy
      rw [hs, List.mem_append]
      simp only [List.mem_append] at hy
      rcases hy with hy | hy | hy
      · exact Or.inl hy
      · exact Or.inl hy
      · exact Or.inr hy
    have hrestA : ∀ y ∈ (Task.run (.repeatN n body) :: rest).flatMap Task.vars,
        y ∈ body.vars ++ live := by
      intro y hy
      simp only [List.flatMap_cons, List.mem_append, Task.vars] at hy
      rcases hy with hy | hy
      · exact List.mem_append.mpr (Or.inl hy)
      · exact List.mem_append.mpr (Or.inr (hrest y hy))
    obtain ⟨c1, hout1⟩ := hbody σ σ1 h1 c (Task.run (.repeatN n body) :: rest)
      hI1 hres hdef hrestA hE
    rcases hout1 with
      ⟨hr1, hI1', hdef1, he1, hres1, hde1, hE1⟩ |
      ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
    · have hI1'' : SInvE σ1 ((Stmt.repeatN n body).vars ++ live) c1 := by
        simpa only [Stmt.vars] using hI1'
      obtain ⟨c2, hout2⟩ :=
        run_repeat_e sigs E live body hbody n σ1 σ' h2 c1 rest hI1''
          (by rw [hres1]; exact hres) hdef1 hrest hE1
      rcases hout2 with
        ⟨hr2, hI2, hdef2, he2, hres2, hde2, hE2⟩ |
        ⟨q, hrQ, heQ, hmemQ, hdefQ, hresQ⟩
      · refine ⟨c2, Or.inl ⟨?_, hI2, hdef2, by rw [he2, he1], by rw [hres2, hres1],
          by rw [hde2, hde1], hE2⟩⟩
        exact Reaches.step (step_run_repeat_succ sigs c rest body n) (Reaches.trans hr1 hr2)
      · refine ⟨c2, Or.inr ⟨q, ?_, heQ, hmemQ, hdefQ, hresQ⟩⟩
        exact Reaches.step (step_run_repeat_succ sigs c rest body n) (Reaches.trans hr1 hrQ)
    · refine ⟨c1, Or.inr ⟨p, ?_, heP, hmemP, hdefP, hresP⟩⟩
      exact Reaches.step (step_run_repeat_succ sigs c rest body n) hrP

theorem run_stmt_e (sigs : List Sig) :
    ∀ (s : Stmt) (E : List Var) (σ : AState) (live : List Var) (σ' : AState),
      s.scalarTry E = true → checkStmt sigs σ live s = .ok σ' →
      SRunE sigs E σ σ' live s
  | .skip, E, σ, live, σ', _, h => by
    have hσ : σ' = σ := by
      unfold checkStmt at h
      exact (pure_ok.mp h.symm)
    subst σ'
    exact run_skip_e sigs E σ live
  | .seq a b, E, σ, live, σ', hs, h => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
    exact run_seq_e sigs E σ σ1 σ' live a b
      (run_stmt_e sigs a E σ (b.vars ++ live) σ1 hs.1 h1)
      (run_stmt_e sigs b E σ1 live σ' hs.2 h2)
  | .letIn x init body, E, σ, live, σ', hs, h => by
    simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨hInitSc, hbodySc⟩ := hs
    let Ebody : List Var := if init.variantLike then x :: E else E
    have hbodyRun : ∀ σb σ1, checkStmt sigs σb live body = .ok σ1 →
        SRunE sigs Ebody σb σ1 live body := by
      intro σb σ1 hc
      exact run_stmt_e sigs body Ebody σb live σ1 (by simpa [Ebody] using hbodySc) hc
    exact run_let_e sigs E σ σ' live x init body Ebody rfl hInitSc hbodyRun h
  | .assign target value, E, σ, live, σ', hs, h => by
    cases target with
    | var x =>
      simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
      obtain ⟨hxNotMem, hvalSc⟩ := hs
      have hxNotE : x ∉ E := of_decide_eq_true hxNotMem
      have hca : checkAssign sigs σ live (.var x) value = .ok σ' := by
        unfold checkStmt at h
        exact h
      exact run_assign_var_e sigs E σ σ' live x value hxNotE hvalSc hca
    | fst q =>
      simp [Stmt.scalarTry] at hs
    | snd q =>
      simp [Stmt.scalarTry] at hs
    | deref q =>
      cases q with
      | var x =>
        simp only [Stmt.scalarTry] at hs
        have hca : checkAssign sigs σ live (.deref (.var x)) value = .ok σ' := by
          unfold checkStmt at h
          exact h
        exact run_assign_deref_e sigs E σ σ' live x value hs hca
      | fst _ => simp [Stmt.scalarTry] at hs
      | snd _ => simp [Stmt.scalarTry] at hs
      | deref _ => simp [Stmt.scalarTry] at hs
  | .tryEnum x okVar body, E, σ, live, σ', hs, h => by
    have hsFull := hs
    simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨⟨hxMem, hokMem⟩, hbodySc⟩ := hs
    obtain ⟨i, okTy, errTy, σb, hxi, hity, hinit, hcopy, hfree, hokNone, hcb, hex⟩ :=
      tryEnum_inv_free h
    have hbodyRun : SRunE sigs E
        ((okVar, ⟨okTy, Init.avail, []⟩) ::
          σ.update x (fun j => { j with init := Init.moved, loans := [] })) σb live body :=
      run_stmt_e sigs body E _ live σb hbodySc hcb
    exact run_try_e sigs h hsFull hxi hity hinit hfree hokNone hcb hex hbodyRun
  | .deferIn cleanup body, E, σ, live, σ', hs, h => by
    simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨⟨hcleanOK, hcleanSc⟩, hbodySc⟩ := hs
    obtain ⟨σ1, σ2, hbdy, he1, hclean, he2, hσ'⟩ := deferIn_inv h
    have hσ1 : σ1 = σ := of_decide_eq_true he1
    have hσ2 : σ2 = σ1 := of_decide_eq_true he2
    have hσeq : σ' = σ := by rw [hσ', hσ2, hσ1]
    have hbdy' : checkStmt sigs σ live body = .ok σ := by
      rw [hσ1] at hbdy
      exact hbdy
    have hclean' : checkStmt sigs σ live cleanup = .ok σ := by
      rw [hσ2] at hclean
      rw [hσ1] at hclean
      exact hclean
    have hrun := run_defer_e sigs E σ live cleanup body false hcleanOK hcleanSc hbdy' hclean'
      (run_stmt_e sigs body E σ live σ hbodySc hbdy')
      (run_stmt_e sigs cleanup E σ live σ hcleanSc hclean')
    have hrun' : SRunE sigs E σ σ live (.deferIn cleanup body) := by simpa using hrun
    rw [hσeq]
    exact hrun'
  | .errDeferIn cleanup body, E, σ, live, σ', hs, h => by
    simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
    obtain ⟨⟨hcleanOK, hcleanSc⟩, hbodySc⟩ := hs
    obtain ⟨σ1, σ2, hbdy, he1, hclean, he2, hσ'⟩ := errDeferIn_inv h
    have hσ1 : σ1 = σ := of_decide_eq_true he1
    have hσ2 : σ2 = σ1 := of_decide_eq_true he2
    have hσeq : σ' = σ := by rw [hσ', hσ2, hσ1]
    have hbdy' : checkStmt sigs σ live body = .ok σ := by
      rw [hσ1] at hbdy
      exact hbdy
    have hclean' : checkStmt sigs σ live cleanup = .ok σ := by
      rw [hσ2] at hclean
      rw [hσ1] at hclean
      exact hclean
    have hrun := run_defer_e sigs E σ live cleanup body true hcleanOK hcleanSc hbdy' hclean'
      (run_stmt_e sigs body E σ live σ hbodySc hbdy')
      (run_stmt_e sigs cleanup E σ live σ hcleanSc hclean')
    have hrun' : SRunE sigs E σ σ live (.errDeferIn cleanup body) := by simpa using hrun
    rw [hσeq]
    exact hrun'
  | .repeatN n body, E, σ, live, σ', hs, h => by
    simp only [Stmt.scalarTry] at hs
    exact run_repeat_e sigs E live body
      (fun σ1 σ2 hc => run_stmt_e sigs body E σ1 (body.vars ++ live) σ2 hs hc) n σ σ' h
  | .cond _ _ _, _, _, _, _, hs, _ => by simp [Stmt.scalarTry] at hs
  | .matchEnum _ _ _ _ _, _, _, _, _, hs, _ => by simp [Stmt.scalarTry] at hs
  | .whileLoop _ _, _, _, _, _, hs, _ => by simp [Stmt.scalarTry] at hs
  | .consume _, _, _, _, _, hs, _ => by simp [Stmt.scalarTry] at hs
  | .ret _, _, _, _, _, hs, _ => by simp [Stmt.scalarTry] at hs

end MosaicCore
